/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Warhammer III's G-buffer guides (taa_dlss.hpp: Ray Reconstruction's and the rays') for the DLSS bridge, as its deferred sun
// light and its reflection resolve read them: the colour's share by metal, specular from the dielectric's F0 to the colour by
// metal with its Fresnel at this view (the camera's rays as BounceViewPositionAt, no depth needed), roughness in the material's y,
// world normals (the view-space normal from all 10 bits of each channel around the view
// axis, turned by inv_view). Water (the flags' class 64, drawn after the first guides: its rays rewrite them): the resolve's
// own F0 0.02 with its Fresnel at this view as every surface [NV: RRG 3.4.2], and gloss, no diffuse [OURS: the G-buffer's colour under
// water is not the water's, and what it lets through is not in this picture's surface; RRG 3.4.1 asks for the transparent surface's]. The sun shaders differ (as in light_bounce.hlsli): diffuse_rule 1: F0 0.08 x colour alpha;
// 2: F0 0.04; 0: F0 0.04, no metal and no flags in this G-buffer, roughness in the material's z, the normal in the upper 8 of
// each 10 bits. Nothing drawn (no unit normal to rebuild): the bare F0. The sky (no G-buffer write: channel 1's xy cleared
// to 0, e = (-1, -1), deep in that set): src: RRG 3.4.1 to 3.4.4: diffuse albedo 0.5, specular albedo 0, normal (0, 0, 0), roughness 0
// (they were channel 2's colour, the bare F0, inv_view's z axis and the material's roughness before). The normals' fourth channel: which surfaces the
// sun lights though turned from it (material_id.hlsli). Foliage (the flags' 128): 24F97B7B's and 9EAD8951's wrapped light and
// light through leaves. Every other one: the highlight, scaled by 1 - sin(roughness x pi / 2) there, not ended (24F97B7B, 9EAD8951,
// CCEF2C1E, F0E2D5EC, 76A707E5). diffuse_rule 0 (18A84893, F9F8CE80): a draw's constant says whether it is skin, the G-buffer does
// not, so all of it. What a surface gives off goes into Ray Reconstruction's own diffuse albedo alone (RrGlowAlbedo).
#include "../twattila/material_id.hlsli"
#include "../twattila/rr_specular.hlsli"

Texture2D<float4> gbuffer_normal : register(t0);    // channel 1
Texture2D<float4> gbuffer_colour : register(t1);    // channel 2
Texture2D<float4> gbuffer_material : register(t2);  // channel 3: x metal, y roughness, alpha the flags (x 255)
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);
RWTexture2D<float4> rr_diffuse_albedo : register(u4);  // Ray Reconstruction's own; unbound without it

cbuffer camera : register(b0) {
  float4x4 inv_view : packoffset(c18);
  float4x4 inv_projection : packoffset(c26);
  float g_vpos_texel_offset : packoffset(c38);
  float4 g_viewport_dimensions : packoffset(c39);
  float2 g_viewport_origin : packoffset(c40);
};

cbuffer guides_settings : register(b1) {
  float diffuse_rule;
  float water_roughness;  // Softer Water Reflections' least roughness on water (0: 0.01)
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 size;
  roughness.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float3 channel = gbuffer_normal[id.xy].xyz;  // z: the light it gives off
  const float2 stored = channel.xy;
  const bool sky = all(stored == 0.f);
  const float2 e = (diffuse_rule > 0.f) ? (stored * 2.f - 1.f) : (float2(uint2(round(stored * 1023.f)) >> 2) * (2.f / 255.f) - 1.f);
  const float rest = 1.f - dot(e, e);
  const float3 view = float3(2.f * e * sqrt(max(rest, 0.f)), 1.f - 2.f * rest);
  const float3 world = mul(view, (float3x3)inv_view);
  const float4 colour = gbuffer_colour[id.xy];
  const float4 material = gbuffer_material[id.xy];
  const bool has_material = diffuse_rule > 0.f;
  const uint flags = has_material ? uint(round(material.a * 255.f)) : 0u;
  const bool water = (flags & 96u) == 64u;
  const float metal = has_material ? material.x : 0.f;
  const float dielectric = (diffuse_rule == 1.f) ? colour.a * 0.08f : 0.04f;
  const float3 specular = water ? (float3)0.02f : lerp((float3)dielectric, colour.rgb, metal);
  const float linear_roughness = saturate(has_material ? material.y : material.z);
  // Water's least roughness: a mirror's 0 has no width for the rays' filter and NVIDIA's denoiser [OURS: the game's water has no roughness].
  const float guide_roughness = water ? max(0.010000086f, water_roughness) : linear_roughness;
  const float2 uv = (float2(id.xy) + 0.5f - g_viewport_origin + g_vpos_texel_offset) * g_viewport_dimensions.zw;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), inv_projection);
  const float n_dot_v = dot(view, normalize(on_ray.xyz / on_ray.w));
  const float3 reflectance = sky ? (float3)0.f : ((rest < 0.f) ? specular : RrSpecularAlbedo(specular, guide_roughness, n_dot_v));
  const float3 diffuse = water ? (float3)0.f : colour.rgb * (1.f - metal) * (1.f - specular);
  diffuse_albedo[id.xy] = float4(sky ? (float3)0.5f : RrDiffuseAlbedo(diffuse, reflectance), 1.f);
  // What the surface gives off, as the sun light adds it to the scene (9EAD8951, 24F97B7B, CCEF2C1E, F0E2D5EC, 76A707E5): z x 255 x
  // colour x (1 - metal). None on water, drawn after the sun light, nor for diffuse_rule 0 (18A84893, F9F8CE80 add none).
  const float3 glow = (sky || water || !has_material) ? (float3)0.f : (channel.z * 255.f * colour.rgb * (1.f - metal));
  rr_diffuse_albedo[id.xy] = float4(sky ? (float3)0.5f : RrDiffuseAlbedo(RrGlowAlbedo(diffuse, glow), reflectance), 1.f);
  specular_albedo[id.xy] = float4(reflectance, 1.f);
  const bool lit_behind = !has_material || (flags & 128u) != 0u;
  normals[id.xy] = sky ? (float4)0.f : float4(normalize(world), lit_behind ? GUIDE_LIT_BEHIND : GUIDE_GLINT);
  roughness[id.xy] = sky ? 0.f : guide_roughness;
}
