/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila Ray Reconstruction's guides of what the game lights in its own draw after the G-buffer (surface_export.hpp:
// ropes and nets), right before Ray Reconstruction runs: at the pixels where that draw's depth is the final one, its own
// surface in place of the ground's behind it; the others keep theirs. The same terms as aa_rr_guides.cs_5_0.hlsl's opaque
// surfaces: that shader's lighting reads its reflectance, gloss and colours as the G-buffer's lights do.
#include "./motion.hlsli"
#include "./rr_specular.hlsli"

Texture2D<float4> t_normal : register(t0);    // world normal, gloss (surface_export.hpp NORMAL)
Texture2D<float4> t_albedo : register(t1);    // diffuse colour, reflectance
Texture2D<float4> t_specular : register(t2);  // specular colour
Texture2D<float> t_drawn_depth : register(t3);
Texture2D<float> t_depth : register(t4);  // the final depth
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);
RWTexture2D<float> specular_hit_distance : register(u4);  // unbound: none kept this frame
cbuffer guides_camera : register(b0) {  // anti_aliasing.hpp GuidesCamera
  float4x4 g_inverse_view_projection;
  float3 g_camera_position;
  float2 g_inverse_render_size;
  float g_water_roughness;
  uint g_reflection_squared_lobe;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 size;
  t_drawn_depth.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float drawn_depth = t_drawn_depth[id.xy];
  if (drawn_depth < 0.f || !MotionDepthMatches(drawn_depth, t_depth[id.xy])) return;
  const float4 normal = t_normal[id.xy];
  const float4 albedo = t_albedo[id.xy];
  const float3 world_normal = normalize(normal.xyz);
  const float game_roughness = (g_reflection_squared_lobe != 0u) ? GlossRoughness(normal.w) : saturate(1.f - normal.w);
  const float linear_roughness =
      ReflectsAsMirror(game_roughness, g_reflection_squared_lobe != 0u) ? 0.f : sqrt(ReflectAlphaOf(game_roughness, g_reflection_squared_lobe != 0u));
  const float2 uv = (float2(id.xy) + 0.5f) * g_inverse_render_size;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), g_inverse_view_projection);
  const float n_dot_v = dot(world_normal, normalize(g_camera_position - on_ray.xyz / on_ray.w));
  const float3 specular = RrSpecularAlbedo(albedo.a * t_specular[id.xy].rgb, linear_roughness, n_dot_v);
  diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(albedo.rgb * (1.f - albedo.a), specular), 1.f);
  specular_albedo[id.xy] = float4(specular, 1.f);
  normals[id.xy] = float4(world_normal, -2.f);  // drawn since, as aa_rr_guides.cs_5_0.hlsl's
  roughness[id.xy] = linear_roughness;
  specular_hit_distance[id.xy] = RrHitDistanceWithoutRay(linear_roughness);
}
