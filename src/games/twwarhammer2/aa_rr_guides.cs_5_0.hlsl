/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Warhammer's and Warhammer II's Ray Reconstruction guides (twattila/anti_aliasing.hpp, at the frame's first sun light
// draw of the main view: its G-buffer channels 1-3) from their G-buffer as their sun light reads it (light_bounce.hlsli):
// diffuse albedo the game's ambient (albedo x (1 - specular colour)), specular albedo the specular colour with its
// Fresnel at this view, world normals from channel 1's spherical angles (xy), linear roughness from its z (gloss), at the
// G-buffer's size (src: RRG 3.4.4 and 4.2.1, alpha = roughness^2). Warhammer II: 1 - gloss itself: its sun (1AB80044) and its
// cube light take it so (both visibility terms' k = (1 - gloss)^2 / 2). Warhammer (GUIDES_LOBE_ROUGHNESS): its lights'
// highlight is Attila's, so the traced lobe's (twattila/rr_specular.hlsli, Host::lobe_roughness_guide).
// Water (the material flag 64), as Attila's: no diffuse albedo, F0 0.02 pre-integrated at its own roughness (src: RRG 3.4.2
// and its Appendix "Specular Albedo Calculation"), that roughness at least 0.03 (Softer Water Reflections: its row).
// The sky (no G-buffer write: channels 1 and 3 cleared to 0; channel 2 holds its colour): src: RRG 3.4.1 / 3.4.2: diffuse
// albedo 0.5, specular albedo 0; 3.4.3 / 3.4.4: normal (0, 0, 0) and roughness 0 (it
// decoded to (0, -1, 0), a valid angle pair, and roughness 1 before). ours: a texel that is 0 in both channels, because
// xy 0 alone is a valid normal here (straight down); a drawn one that is (down, gloss 0, no specular, no flags) is guided
// as sky.
#include "../twattila/rr_specular.hlsli"

Texture2D<float4> gbuffer_normal : register(t0);     // world normal (spherical angles in xy), gloss
Texture2D<float4> gbuffer_colour : register(t1);     // albedo
Texture2D<float4> gbuffer_constants : register(t2);  // specular colour, the material's flags (w x 255)
RWTexture2D<unorm float4> diffuse_albedo : register(u0);
RWTexture2D<unorm float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);
cbuffer guides_camera : register(b0) {
  float4x4 g_inverse_view_projection;  // as the depth was drawn (anti_aliasing.hpp GuidesCamera)
  float3 g_camera_position;
  float2 g_inverse_render_size;  // starts the next register, as GuidesCamera's padding keeps it
  float g_water_roughness;         // GuidesCamera::water_roughness (0: 0.03)
  uint g_reflection_squared_lobe;  // GuidesCamera::reflection_squared_lobe (1: Squared Lobe); GUIDES_LOBE_ROUGHNESS only
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 size;
  roughness.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float4 normal = gbuffer_normal[id.xy];
  const float4 constants = gbuffer_constants[id.xy];
  const bool sky = all(normal == 0.f) && all(constants == 0.f);
  const float3 specular = saturate(constants.rgb);
  const bool water = !sky && (uint(constants.w * 255.f + 0.5f) & 64u) != 0u;
  diffuse_albedo[id.xy] = float4(sky ? (float3)0.5f : (water ? (float3)0.f : gbuffer_colour[id.xy].rgb * (1.f - specular)), 1.f);
  const float2 angles = normal.xy * float2(3.14159265f, 6.2831853f) - float2(1.57079633f, 3.14159265f);
  float2 sines;
  float2 cosines;
  sincos(angles, sines, cosines);
  const float3 world_normal = float3(cosines.y * cosines.x, sines.x, sines.y * cosines.x);
  const float gbuffer_roughness = saturate(1.f - normal.z);
#ifdef GUIDES_LOBE_ROUGHNESS
  const float linear_roughness = (gbuffer_roughness < MIRROR_ROUGHNESS) ? 0.f : sqrt(ReflectAlphaOf(gbuffer_roughness, g_reflection_squared_lobe != 0u));
#else
  const float linear_roughness = gbuffer_roughness;
#endif
  const float water_roughness = max(0.0300061f, g_water_roughness);
  const float2 uv = (float2(id.xy) + 0.5f) * g_inverse_render_size;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), g_inverse_view_projection);
  const float n_dot_v = dot(world_normal, normalize(g_camera_position - on_ray.xyz / on_ray.w));
  const float3 surface_specular = water ? RrSpecularAlbedo((float3)0.02f, water_roughness, n_dot_v) : RrSpecularAlbedo(specular, linear_roughness, n_dot_v);
  specular_albedo[id.xy] = float4(sky ? (float3)0.f : surface_specular, 1.f);
  normals[id.xy] = float4(sky ? (float3)0.f : world_normal, 0.f);
  roughness[id.xy] = sky ? 0.f : (water ? water_roughness : linear_roughness);
}
