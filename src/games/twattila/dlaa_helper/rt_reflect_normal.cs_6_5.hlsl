/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The guides' normals as the light was drawn about them (rt_path.hlsli TexelSurface, ReflectPixel; rt_rtxdi_pt_bridge.hlsli
// RAB_GetGBufferSurface; rt_lobe_normal.hlsli), in place, their alpha kept: for Ray Reconstruction, whose device opens this very
// texture, AMD's and NRD's front [NV: RTXDI FullSample RasterizedGBuffer.hlsl:159 hands on the bent normal]. Behind the request's own
// rays; the reflections' read what the paths' request bent. The specular albedo goes with the normal where the surfaces' F0 is there (Reflections on);
// without it it stays by the game's normal.
// Two builds (build.ps1). RT_REFLECT_NORMAL, the reflections' request: every pixel with a place and a normal; behind ReSTIR PT's shine
// a solid the draw named and what shines. RT_SOLID_NORMAL (SOLID_NORMALS), the paths' request: those solids alone. It cannot ask which
// request it is: PATH_REFLECT_ENVIRONMENT shares its bit with PATH_PERMUTE. CONTROL_REFLECT_NORMAL_SHINING (tests): only what shines.
#include "./rt_path.hlsli"

RWTexture2D<float4> guide_normals_written : register(u174);
RWTexture2D<float4> specular_albedo_written : register(u180);  // R11G11B10_FLOAT; null without the surfaces' F0

[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const float4 position = positions[id];
  const float4 guide = guide_normals_written[id];
  if (position.w <= 0.f || dot(guide.xyz, guide.xyz) <= 0.5f) return;
  // A solid the draw named: its light stands about the bent normal, matte or not. Below 0: the water's and what was drawn since.
  const DrawnFace face = DrawnFaceAt(int2(id), StartPlace(position));
  const bool solid = guide.a >= 0.f && any(face.normal != 0.f) && !face.plant;
#if defined(SOLID_NORMALS)
  if (!solid) return;
#endif
#if !defined(MUTANT_REFLECT_NORMAL_RIVERS)  // tests: a river's bent like the ground's
  if (FollowsWaves(id, normalize(Camera() - position.xyz))) return;  // its rays leave about the waves' mean, which the guide holds
#endif
#if defined(CONTROL_REFLECT_NORMAL_SHINING)
  if (GuideHas(guide.a, NO_SHINE_MARK)) return;
#endif
  // Behind ReSTIR PT's shine the normal its light was drawn about (rt_rtxdi_pt_bridge.hlsli RAB_GetGBufferSurface) [NV: RTXDI FullSample
  // FinalShading.hlsl:206 primarySurface.normal]: a solid's always, else what does not shine keeps the one it came with, what does gets its shine's.
  if ((lights_in_bounce & LIGHTS_SHINE_IN_PATHS) != 0u && !solid && !any(specular_f0_guide[id].rgb > 0.f)) return;
  const Neighbours neighbours = LoadNeighbours(int2(id));
  const float3 surface_normal = SurfaceNormalOf(int2(id), position, neighbours);
  const float3 view = normalize(Camera() - position.xyz);
  const float3 normal = LobeNormal(normalize(guide.xyz), PlaneKnown(int2(id), position, surface_normal, neighbours, true) ? surface_normal : 0.f, view);
  guide_normals_written[id] = float4(normal, guide.a);
  // Ray Reconstruction's specular albedo by the same normal [NV: dxvk-remix gbuffer_guides_output.slangh:143-144, :170-173], where it
  // is another than the guide's; water's own stays.
  if (guide.a >= 0.f && any(normal != normalize(guide.xyz))) {
    specular_albedo_written[id] = float4(RrSpecularAlbedo(LobeF0(specular_f0_guide[id].rgb), guide_roughness[id], dot(normal, view)), 1.f);
  }
}
