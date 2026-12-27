/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The guides' normals as the whole reflections' lobes were drawn about them (rt_path.hlsli ReflectPixel; rt_lobe_normal.hlsli), in
// place, their alpha kept: for Ray Reconstruction, whose device opens this very texture, and NRD's front [NV: RTXDI FullSample
// RasterizedGBuffer.hlsl:159 hands on the bent normal]. After the reflections' rays, whose hits on the screen read the G-buffer's own.
// At every pixel with a place and a normal; behind ReSTIR PT's shine only where the material shines. CONTROL_REFLECT_NORMAL_SHINING
// (tests): only there without it too.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_reflect_normal.h -Vn RT_REFLECT_NORMAL.
#include "./rt_path.hlsli"

RWTexture2D<float4> guide_normals_written : register(u174);
RWTexture2D<float4> specular_albedo_written : register(u180);  // R11G11B10_FLOAT; null without the surfaces' F0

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
  if (GuideHas(guide.a, NO_SHINE_MARK)) return;
#endif
  // Behind ReSTIR PT's shine the normal its light was drawn about (rt_rtxdi_pt_bridge.hlsli RAB_GetGBufferSurface) [NV: RTXDI FullSample
  // FinalShading.hlsl:206 primarySurface.normal]: what does not shine keeps the one it came with, grass, leaves and cloth know no plane [OURS OP-256].
  const bool in_paths = (lights_in_bounce & LIGHTS_SHINE_IN_PATHS) != 0u;
  if (in_paths && !any(specular_f0_guide[id].rgb > 0.f)) return;
  const Neighbours neighbours = LoadNeighbours(int2(id));
  const float3 surface_normal = SurfaceNormalOf(int2(id), position, neighbours);
  const float3 view = normalize(Camera() - position.xyz);
  const bool strand = in_paths && NrdMaterialId(guide.a) == 2.f;
  const float3 normal = LobeNormal(normalize(guide.xyz), (!strand && PlaneTrusted(position, surface_normal, neighbours, true)) ? surface_normal : 0.f, view);
  guide_normals_written[id] = float4(normal, guide.a);
  // Ray Reconstruction's specular albedo by the same normal [NV: dxvk-remix gbuffer_guides_output.slangh:143-144, :170-173], where it
  // is another than the guide's; water's own stays.
  if (guide.a >= 0.f && any(normal != normalize(guide.xyz))) {
    specular_albedo_written[id] = float4(RrSpecularAlbedo(LobeF0(specular_f0_guide[id].rgb), guide_roughness[id], dot(normal, view)), 1.f);
  }
}
