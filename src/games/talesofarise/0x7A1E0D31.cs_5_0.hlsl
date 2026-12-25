/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// DLSS Ray Reconstruction's guides (the helper's, twattila/dlaa_bridge.hpp) from UE 4.21's G-buffer (copied at Bandai's
// lighting pass; the render size, at the bridge textures' top-left): the
// diffuse albedo (base colour x (1 - metallic)), the specular albedo (F0 = lerp(0.08 x specular, base colour, metallic)
// through NVIDIA's EnvBRDFApprox2 at the pixel's N.V), the world normal and the roughness; Bandai's characters by their own terms
// (ue_material.hlsli). Sky and unlit pixels (no normal):
// the guide's sky values (DLSS-RR integration guide 310.9.16, 3.4.1-3.4.4: diffuse 0.5, specular 0, normal 0, roughness 0).
#include "../talesofarise_dlss/ue_material.hlsli"
#include "../twattila/rr_specular.hlsli"

Texture2D<float4> GBufferA : register(t0);  // world normal x 0.5 + 0.5
Texture2D<float4> GBufferB : register(t1);  // metallic, specular, roughness, shading model
Texture2D<float4> GBufferC : register(t2);  // base colour
RWTexture2D<unorm float4> DiffuseAlbedo : register(u0);
RWTexture2D<unorm float4> SpecularAlbedo : register(u1);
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
  const uint model = UeShadingModel(material);
  const float metallic = UeMetallic(material);
  const float roughness = UeRoughness(material);
  float3 f0 = lerp(0.08f * saturate(material.g), base_colour, metallic);
  // A character's reflection: Schlick's with a strength in front, as the game's passes add their light cube (0x7EF5B0CC, 0xCB0EC552):
  // 2y x (0.2 + 0.8 x roughness), the strength inside F0 [KHR_materials_specular; NV: vk_gltf_renderer gltf_material_eval.h.slang:634,
  // gltf_pathtrace.slang:276].
  if (model >= UE_MODEL_CHARACTER) {
    f0 = saturate(2.f * material.g * (0.2f + 0.8f * max(roughness, 0.04f)) * ((model == UE_MODEL_CHARACTER_METAL) ? 1.f : material.r));
  }
  // N.V with the pixel's view ray (view x right, y up, z forward).
  const float2 ndc = (float2(id.xy) + 0.5f) / float2(extent) * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 view_ray = normalize(float3(ndc / projection, 1.f));
  const float3 view_normal = normal.x * world_to_view[0].xyz + normal.y * world_to_view[1].xyz + normal.z * world_to_view[2].xyz;
  const float n_dot_v = saturate(dot(view_normal, -view_ray));
  DiffuseAlbedo[id.xy] = float4(base_colour * (1.f - metallic), 1.f);
  SpecularAlbedo[id.xy] = float4(RrSpecularAlbedo(f0, roughness, n_dot_v), 1.f);
  Normals[id.xy] = float4(normal, 0.f);
  Roughness[id.xy] = roughness;
}
