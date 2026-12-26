/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2's Ray-Traced Water Reflections (ray_tracing.hpp WaterSurface, before the reflections' first pass ssrhiz00): the water (the
// sea, rivers and lakes, the campaign map's) is drawn after the sun light draw, which the guides come from, and before the reflections,
// its normal, roughness and mark in the G-buffer. Where the mark stands: the guides of water (u1-u4: no diffuse albedo, specular albedo
// F0 0.02 pre-integrated at this view and roughness (RrSpecularAlbedo), the water's own normal and roughness, 0 the sea's and
// the rivers' (0.05, a mirror's), or Softer Water Reflections' more), its depth (u0) and the water mask (u5: 1); elsewhere the scene's depth, the guides as
// written, mask 0. The depth is the game's, or where a water's draw did not write it the nearer of it and: the sea's plane (its vertex
// shader's g_decal_ocean_projection_plane; g_sea), each pixel's view ray against it where the scene lies under it; the water planes'
// meshes, drawn again depth-only (t1, g_meshes).
#include "../twattila/rr_specular.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 view_projection : packoffset(c10);
  float4x4 inv_view_projection : packoffset(c30);
}

cbuffer water_plane : register(b1)
{
  float4 g_plane;  // the sea: normal (up), w: dot(normal, p) + w is 0 on the water
  uint2 g_render_size;
  uint g_sea;     // the plane is the sea's, whose draw wrote no depth
  uint g_meshes;  // t1 holds the water planes' depth
  float g_water_roughness;  // Softer Water Reflections' least roughness (0: the water's own)
};

Texture2D<float> depth_tex : register(t0);   // ssrhiz00's t0
Texture2D<float> meshes_tex : register(t1);  // the water planes' depth (cleared to 1)
Texture2D<float4> gbuffer_normal : register(t2);     // spherical angles in xy: the water's own waves where it drew
Texture2D<float4> gbuffer_constants : register(t3);  // roughness in y, the marks / 255 in w (64: water)
RWTexture2D<float> surface_depth : register(u0);
RWTexture2D<unorm float4> diffuse_albedo : register(u1);
RWTexture2D<unorm float4> specular_albedo : register(u2);
RWTexture2D<float4> normals : register(u3);
RWTexture2D<unorm float> roughness : register(u4);
RWTexture2D<unorm float> water_mask : register(u5);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (any(id.xy >= g_render_size)) return;
  const float depth = depth_tex.Load(int3(id.xy, 0));
  const float4 constants = gbuffer_constants.Load(int3(id.xy, 0));
  const bool water = (uint(round(constants.w * 255.f)) & 64u) != 0u;  // as the game's own reflections ask (F87ECE85, 5C0AF498)
  const float2 uv = (float2(id.xy) + 0.5f) / float2(g_render_size);
  float surface = depth;
  if (water && g_sea != 0u)
  {
    const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_view_projection);
    const float3 scene = on_ray.xyz / on_ray.w;
    const float camera_side = dot(g_plane.xyz, camera_position) + g_plane.w;
    const float scene_side = dot(g_plane.xyz, scene) + g_plane.w;
    if (camera_side > 0.f && scene_side < 0.f)
    {
      const float3 on_water = camera_position + (scene - camera_position) * (camera_side / (camera_side - scene_side));
      const float4 clip = mul(float4(on_water, 1.f), view_projection);
      surface = min(surface, clip.z / clip.w);
    }
  }
  if (water && g_meshes != 0u) surface = min(surface, meshes_tex.Load(int3(id.xy, 0)));
  if (water)
  {
    const float2 angles = gbuffer_normal.Load(int3(id.xy, 0)).xy * float2(3.14159265f, 6.2831853f) - float2(1.57079633f, 3.14159265f);
    float2 sines;
    float2 cosines;
    sincos(angles, sines, cosines);
    const float3 normal = float3(cosines.y * cosines.x, sines.x, sines.y * cosines.x);  // as rt_guides
    diffuse_albedo[id.xy] = float4(0.f, 0.f, 0.f, 1.f);
    const float4 on_water = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), surface, 1.f), inv_view_projection);
    const float3 to_camera = normalize(camera_position - on_water.xyz / on_water.w);
    // A roughness whose square is under the narrowest lobe is a mirror's, told as 0 (the rivers' 0.05) [NV: Falcor
    // StandardMaterialInstance.slang:141-144, falcor2 gltf_material_instance.slang:200-203].
    const float water_roughness = max((constants.y * constants.y < LEAST_REFLECT_ALPHA) ? 0.f : constants.y, g_water_roughness);
    specular_albedo[id.xy] = float4(RrSpecularAlbedo((float3)0.02f, water_roughness, dot(normal, to_camera)), 1.f);
    normals[id.xy] = float4(normal, 0.f);
    roughness[id.xy] = water_roughness;
  }
  surface_depth[id.xy] = surface;
  water_mask[id.xy] = water ? 1.f : 0.f;
}
