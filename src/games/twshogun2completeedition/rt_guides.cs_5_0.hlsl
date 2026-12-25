/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray tracing's G-buffer guides (ray_tracing.hpp; the helper's reflections and paths read them) from Shogun 2's G-buffer
// as its sun light reads it: diffuse albedo (colour x (1 - metallic) x 0.96), specular albedo (F0, 0.04 toward the colour with
// metallic, pre-integrated at this view and roughness: RrSpecularAlbedo), world normals from the normal's spherical angles
// (xy), roughness 1 - the constants' y. The sky (no depth): NVIDIA's defaults, diffuse 0.5 and the others 0 [NV: DLSS-RR
// Integration Guide 3.4.2-3.4.4], as twattila/aa_rr_guides.cs_5_0.hlsl. The normals' fourth channel: which surfaces the sun
// lights though turned from it (material_id.hlsli). Foliage (the constants' alpha 128, as sunlight00-03 read it): wrapped light.
// Every other one: the highlight, scaled by 1 - sin(roughness x pi / 2) there, not ended.
#include "../twattila/material_id.hlsli"
#include "../twattila/rr_specular.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 inv_view_projection : packoffset(c30);
  float4 g_viewport_dimensions : packoffset(c38);
}

Texture2D<float4> gbuffer_normal : register(t0);     // spherical angles in xy
Texture2D<float4> gbuffer_colour : register(t1);
Texture2D<float4> gbuffer_constants : register(t2);  // metallic, gloss, alpha the flags (x 255)
Texture2D<float> gbuffer_depth : register(t3);
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 size;
  roughness.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float3 colour = gbuffer_colour[id.xy].rgb;
  const float4 constants = gbuffer_constants[id.xy];
  const float depth = gbuffer_depth[id.xy];
  if (depth >= 1.f) {
    diffuse_albedo[id.xy] = float4(0.5f, 0.5f, 0.5f, 1.f);
    specular_albedo[id.xy] = float4(0.f, 0.f, 0.f, 1.f);
    normals[id.xy] = 0.f;
    roughness[id.xy] = 0.f;
    return;
  }
  const float2 angles = gbuffer_normal[id.xy].xy * float2(3.14159265f, 6.2831853f) - float2(1.57079633f, 3.14159265f);
  float2 sines;
  float2 cosines;
  sincos(angles, sines, cosines);
  const float3 normal = float3(cosines.y * cosines.x, sines.x, sines.y * cosines.x);
  const bool foliage = (uint(round(constants.a * 255.f)) & 128u) != 0u;
  normals[id.xy] = float4(normal, foliage ? GUIDE_LIT_BEHIND : GUIDE_GLINT);
  const float linear_roughness = saturate(1.f - constants.y);
  roughness[id.xy] = linear_roughness;
  const float2 uv = (float2(id.xy) + 0.5f) * g_viewport_dimensions.zw;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_view_projection);
  const float3 to_camera = normalize(camera_position - on_ray.xyz / on_ray.w);
  const float3 specular = RrSpecularAlbedo(lerp(0.04f, colour, constants.x), linear_roughness, dot(normal, to_camera));
  diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(colour * (1.f - constants.x) * 0.96f, specular), 1.f);
  specular_albedo[id.xy] = float4(specular, 1.f);
}
