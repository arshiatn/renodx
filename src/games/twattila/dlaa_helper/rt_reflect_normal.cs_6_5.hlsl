/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The guides' normals as the whole reflections' lobes were drawn about them (rt_path.hlsli ReflectPixel; rt_lobe_normal.hlsli), in
// place, their alpha kept: for Ray Reconstruction, whose device opens this very texture, and NRD's front [NV: RTXDI FullSample
// RasterizedGBuffer.hlsl:159 hands on the bent normal]. After the reflections' rays, whose hits on the screen read the G-buffer's own.
// At every pixel with a place and a normal. CONTROL_REFLECT_NORMAL_SHINING (tests): only where the material shines.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_reflect_normal.h -Vn RT_REFLECT_NORMAL.
#include "./rt_path.hlsli"

RWTexture2D<float4> guide_normals_written : register(u174);

[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id];
  const float4 guide = guide_normals_written[id];
  if (position.w <= 0.f || dot(guide.xyz, guide.xyz) <= 0.5f) return;
#if !defined(MUTANT_REFLECT_NORMAL_RIVERS)  // tests: a river's bent like the ground's
  if (FollowsWaves(id, normalize(Camera() - position.xyz))) return;  // its rays leave about the waves' mean, which the guide holds
#endif
#if defined(CONTROL_REFLECT_NORMAL_SHINING)
  if (guide.a == 1.f) return;
#endif
  const Neighbours neighbours = LoadNeighbours(int2(id));
  const float3 surface_normal = SurfaceNormalOf(int2(id), position, neighbours);
  guide_normals_written[id] = float4(LobeNormal(normalize(guide.xyz), PlaneTrusted(position, surface_normal, neighbours, true) ? surface_normal : 0.f,
                                                normalize(Camera() - position.xyz)),
                                     guide.a);
}
