/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Pharaoh's Ray Reconstruction guides (twattila/anti_aliasing.hpp: at the frame's first sun light draw of the main view
// from its G-buffer channels 1-3, and again from them after the water, at the sky dome) as its sun light
// (directionallight.hlsl, F883F5B2's bytes) reads the G-buffer. Diffuse albedo: the game's ambient, albedo x (1 - the
// specular colour). Specular albedo: the specular colour as F0 with its Fresnel, pre-integrated at this view and roughness
// (twattila/rr_specular.hlsli, NVIDIA's EnvBRDFApprox2: DLSS-RR integration guide 3.4.2 and its appendix), as Troy's.
// Roughness: 1 - gloss, the sun's reflection's. Emissive pixels (flags 2 + 8: the sun draws them 4 x their albedo, unlit):
// neither, and in Ray Reconstruction's own diffuse guide (u6) that light mixed in as NVIDIA's RTXPT does
// (RrGlowAlbedo). Water (flags 64 alone: water_troy 833E7963 writes its G-buffer after the sun draw, albedo 1 and gloss 1): no
// diffuse albedo, its own Fresnel's 0.02, nearly smooth (Softer Water Reflections: at least g_water_roughness).
// The sky (no G-buffer write: the cleared channel 1, xy 0, an encoding no normal has, |e|^2 = 2 > 1): src: RRG 3.4.3 /
// 3.4.4: normal (0, 0, 0) and roughness 0 (it decoded to (0, -1, 0) and roughness 1 before); 3.4.1 / 3.4.2: diffuse albedo
// 0.5, specular albedo 0.
#include "../twattila/rr_specular.hlsli"

Texture2D<float4> gbuffer_normal : register(t0);     // world normal (encoded in xy), gloss
Texture2D<float4> gbuffer_colour : register(t1);     // albedo (an sRGB view: linear here)
Texture2D<float4> gbuffer_constants : register(t2);  // specular colour (skin: a second normal in xy, one specular number in z), flags (w x 255)
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);
RWTexture2D<float4> rr_diffuse_albedo : register(u6);  // unbound without Ray Reconstruction
cbuffer guides_camera : register(b0) {
  float4x4 g_inverse_view_projection;  // as the depth was drawn (anti_aliasing.hpp GuidesCamera)
  float3 g_camera_position;
  float2 g_inverse_render_size;  // starts the next register, as GuidesCamera's padding keeps it
  float g_water_roughness;       // GuidesCamera::water_roughness (0: 0.01)
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 size;
  roughness.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float4 normal = gbuffer_normal[id.xy];
  const float4 constants = gbuffer_constants[id.xy];
  const uint flags = (uint)round(255.f * constants.w);
  // Skin (flags 8): the specular colour is z alone, as the game's skin lights read it (E238D4C7, E6468FBB).
  const float3 specular = (flags == 8u) ? constants.zzz : float3(constants.xy, ((flags & 128u) != 0u) ? constants.x : constants.z);
  const bool emissive = (flags & 10u) == 10u;
  const bool water = flags == 64u;
  const bool sky = all(normal.xy == 0.f);
  const float2 encoded = normal.xy * 2.f - 1.f;
  const float y = max(0.f, 1.f - dot(encoded, encoded));
  const float3 world = float3(2.f * encoded.x * sqrt(y), 2.f * y - 1.f, 2.f * encoded.y * sqrt(y));
  const float3 world_normal = sky ? (float3)0.f : normalize(world);
  const float linear_roughness = saturate(1.f - normal.z);
  const float2 uv = (float2(id.xy) + 0.5f) * g_inverse_render_size;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), g_inverse_view_projection);
  const float n_dot_v = dot(world_normal, normalize(g_camera_position - on_ray.xyz / on_ray.w));
  const float3 colour = gbuffer_colour[id.xy].rgb;
  const float3 diffuse = (emissive || water) ? (float3)0.f : colour * saturate(1.f - specular);
  float3 reflectance = RrSpecularAlbedo(saturate(specular), linear_roughness, n_dot_v);
  if (water) reflectance = 0.02f;
  if (sky || emissive) reflectance = 0.f;
  diffuse_albedo[id.xy] = float4(sky ? (float3)0.5f : RrDiffuseAlbedo(diffuse, reflectance), 1.f);
  rr_diffuse_albedo[id.xy] =
      float4(sky ? (float3)0.5f : RrDiffuseAlbedo(emissive ? RrGlowAlbedo(diffuse, 4.f * colour) : diffuse, reflectance), 1.f);
  specular_albedo[id.xy] = float4(reflectance, 1.f);
  normals[id.xy] = float4(world_normal, 0.f);
  roughness[id.xy] = sky ? 0.f : (water ? max(0.009999897f, g_water_roughness) : linear_roughness);
}
