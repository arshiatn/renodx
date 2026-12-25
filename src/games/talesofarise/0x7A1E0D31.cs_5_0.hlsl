/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// DLSS Ray Reconstruction's guides (the helper's, twattila/dlaa_bridge.hpp) from UE 4.21's G-buffer (copied at Bandai's
// lighting pass; the render size, at the bridge textures' top-left): the
// diffuse albedo (base colour x (1 - metallic)), the specular albedo (F0 = lerp(0.08 x specular, base colour, metallic)
// through NVIDIA's EnvBRDFApprox2 at the pixel's N.V), the world normal and the roughness. Sky and unlit pixels (no normal):
// the guide's sky values (DLSS-RR integration guide 310.9.16, 3.4.1-3.4.4: diffuse 0.5, specular 0, normal 0, roughness 0). Every
// surface gets a sun ray, turned from the sun too (material_id.hlsli): lighting00 to 05 choose between the lit colour and the shadow's
// tint by the mask alone, with no N.L beside it, so nowhere is the light it scales 0 [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:491].
#include "../twattila/material_id.hlsli"
#include "../twattila/rr_specular.hlsli"

Texture2D<float4> GBufferA : register(t0);  // world normal x 0.5 + 0.5
Texture2D<float4> GBufferB : register(t1);  // metallic, specular, roughness, shading model
Texture2D<float4> GBufferC : register(t2);  // base colour
RWTexture2D<float4> DiffuseAlbedo : register(u0);
RWTexture2D<float4> SpecularAlbedo : register(u1);
RWTexture2D<float4> Normals : register(u2);
RWTexture2D<unorm float> Roughness : register(u3);

cbuffer Guides : register(b0) {
  float4 world_to_view[3];  // View.TranslatedWorldToView's rows (a rotation for directions)
  float2 projection;        // View.ViewToClip _m00, _m11
  uint2 extent;             // the render size
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= extent)) return;
  const int3 pixel = int3(id.xy, 0);
  const float3 encoded = GBufferA.Load(pixel).xyz;
  const float4 material = GBufferB.Load(pixel);
  const float3 base_colour = GBufferC.Load(pixel).rgb;
  float3 normal = encoded * 2.f - 1.f;
  const float normal_length = length(normal);
  // Unlit: a normal of length 0 (encoded 0.5). Sky: the G-buffer cleared to 0, which no unit normal encodes to.
  if (!(normal_length > 0.099986546f) || all(encoded == 0.f)) {
    DiffuseAlbedo[id.xy] = 0.5f;
    SpecularAlbedo[id.xy] = 0.f;
    Normals[id.xy] = 0.f;
    Roughness[id.xy] = 0.f;
    return;
  }
  normal /= normal_length;
  const float metallic = saturate(material.r);
  const float specular = saturate(material.g);
  const float roughness = saturate(material.b);
  const float3 f0 = lerp(0.08f * specular, base_colour, metallic);
  // N.V with the pixel's view ray (view x right, y up, z forward).
  const float2 ndc = (float2(id.xy) + 0.5f) / float2(extent) * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 view_ray = normalize(float3(ndc / projection, 1.f));
  const float3 view_normal = normal.x * world_to_view[0].xyz + normal.y * world_to_view[1].xyz + normal.z * world_to_view[2].xyz;
  const float n_dot_v = saturate(dot(view_normal, -view_ray));
  const float3 specular_albedo = RrSpecularAlbedo(f0, roughness, n_dot_v);
  DiffuseAlbedo[id.xy] = float4(RrDiffuseAlbedo(base_colour * (1.f - metallic), specular_albedo), 1.f);
  SpecularAlbedo[id.xy] = float4(specular_albedo, 1.f);
  Normals[id.xy] = float4(normal, GUIDE_LIT_BEHIND);
  Roughness[id.xy] = roughness;
}
