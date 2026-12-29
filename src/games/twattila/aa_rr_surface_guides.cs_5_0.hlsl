/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila Ray Reconstruction's guides of what the game lights in its own draw after the G-buffer (surface_export.hpp:
// what fades), right before Ray Reconstruction runs: at the pixels where that draw's depth is the final one, its own
// surface over the guides of what stands behind it (aa_rr_guides; TW_RR_LATE leaves them there); the others keep theirs. The
// same terms as aa_rr_guides.cs_5_0.hlsl's opaque surfaces: that shader's lighting reads its reflectance, gloss and colours as
// the G-buffer's lights do.
// - How much over: the alpha the game lays its colour over the scene with, for both albedos and the roughness [NV: NVIDIA's Godot
//   fork 49a825d raytracing_closest_hit_common_inc.glsl:788-804, `p_cover`; the rule that never both albedos are 0 on the mix,
//   raytracing_common_inc.glsl:105-116]. The F0 with them. Normal and hit distance are its own, whole, as the depth and the motion are
//   [NV: DLSS-RR Integration Guide 310.9.16 3.4.1, 3.4.3: of one surface; aa_rr_guides' water the same].
// - Where the rays brought its reflection (t_reflection): the distance they found, 0 where none left the surface, and the normal their
//   lobe was drawn about for both guides that take one, as on the ground (dlaa_helper/rt_reflect_normal.cs_6_5.hlsl) [NV: dxvk-remix
//   gbuffer_guides_output.slangh:143-144, :170-173].
#include "./dlaa_helper/rt_lobe_normal.hlsli"
#include "./forward_surface.hlsli"
#include "./motion.hlsli"
#include "./rr_specular.hlsli"

Texture2D<uint4> t_material : register(t0);  // surface_export.hpp MATERIAL
Texture2D<uint2> t_drawn : register(t1);     // DRAWN
Texture2D<float> t_depth : register(t2);     // the final depth
Texture2D<float4> t_reflection : register(t3);  // dlaa_bridge.h Shared::rt_late_reflection; unbound: no answer in this frame
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);
RWTexture2D<float> specular_hit_distance : register(u4);  // unbound: none kept this frame
RWTexture2D<unorm float4> specular_f0 : register(u5);     // as aa_rr_guides.cs_5_0.hlsl's; unbound: nobody asks
static const uint GAME_SHINE = 128u;  // anti_aliasing.hpp GAME_SHINE
cbuffer guides_camera : register(b0) {  // anti_aliasing.hpp GuidesCamera
  float4x4 g_inverse_view_projection;
  float3 g_camera_position;
  float2 g_inverse_render_size;
  float g_water_roughness;
  uint g_reflection_squared_lobe;
  uint g_water_guide;
  uint2 g_unused;
  uint g_late_layers;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 size;
  t_drawn.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const uint2 drawn = t_drawn[id.xy];
  if (drawn.x == 0u || !MotionDepthMatches(asfloat(drawn.x), t_depth[id.xy])) return;
  const ForwardSurface surface = UnpackForwardSurface(t_material[id.xy], drawn);
  const float game_roughness = GlossReflectRoughness(1.f - surface.roughness, g_reflection_squared_lobe != 0u);
  // GAME_SHINE as in aa_rr_guides.cs_5_0.hlsl: the width of the light that Ray Reconstruction cleans here where no ray's lobe stands in it
  // [OURS OP-656, the join of the two: NVIDIA's guide wants the roughness of the light that is shown, which is the game's own shine then
  // (DLSS-RR 310.9.16 3.4.4). Fading skin counts as every other surface: its draw has no mark for it].
  const float linear_roughness = ((g_late_layers & GAME_SHINE) != 0u) ? GameShineRoughness(1.f - surface.roughness, false)
                                                                     : ReflectGuideRoughness(game_roughness, g_reflection_squared_lobe != 0u);
  const float2 uv = (float2(id.xy) + 0.5f) * g_inverse_render_size;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), g_inverse_view_projection);
  const float3 view = normalize(g_camera_position - on_ray.xyz / on_ray.w);
  const float4 reflection = t_reflection[id.xy];
  float3 normal = surface.normal;
  if (reflection.w != 0.f) normal = LobeNormal(normal, any(surface.triangle_normal != 0.f) ? surface.triangle_normal : normal, view);
  const float cover = surface.alpha;
  const float3 f0 = ForwardF0(surface);
  const float3 specular = lerp(specular_albedo[id.xy].rgb, RrSpecularAlbedo(f0, linear_roughness, dot(normal, view)), cover);
  const float3 diffuse = lerp(diffuse_albedo[id.xy].rgb, surface.albedo * (1.f - surface.reflectance), cover);
  diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(diffuse, specular), 1.f);
  specular_albedo[id.xy] = float4(specular, 1.f);
  normals[id.xy] = float4(normal, -2.f);  // drawn since, as aa_rr_guides.cs_5_0.hlsl's
  roughness[id.xy] = lerp(roughness[id.xy], linear_roughness, cover);
  specular_hit_distance[id.xy] = (reflection.w != 0.f) ? max(reflection.w, 0.f) : RrHitDistanceWithoutRay(linear_roughness);
  specular_f0[id.xy] = float4(pow(lerp(pow(specular_f0[id.xy].rgb, 2.2f), f0, cover), 1.f / 2.2f), 0.f);
}
