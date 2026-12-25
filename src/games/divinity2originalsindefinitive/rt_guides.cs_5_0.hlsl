/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The G-buffer guides (ray_tracing.hpp; Ray Reconstruction, the paths and the reflections read them) from the G-buffer as
// DeferredSky lights it (PBR.shdh DecodeGBufferData, 518005B9): the diffuse colour (GBuffer2 x (1 - the metal mask)), the
// specular colour as its IBL takes it (F0 = lerp(0.16 x reflectance^2, base colour, metal) x the LUT's scale + its bias at
// N.V and the roughness), the world normal (GBuffer1's stereographic view-space normal, x 3.5554 - 1.7777, turned by the
// View's rotation transposed: its invViewMatrix) and the roughness the game lights with (max(0.09, GBuffer3.x),
// perceptual: GGX's alpha its square, PBR.shdh). The sky (linear depth 1): diffuse 0.5, specular, normal and roughness 0
// [NV: DLSS-RR Integration Guide 310.9.16 3.4.1 - 3.4.4], as twattila/aa_rr_guides. The unlit shading model: no colours,
// roughness 1 [OURS: the guide names no value for unlit surfaces; the paths and the reflections read this guide too, and
// roughness 1 keeps them from tracing a mirror there]. Ray Reconstruction's own diffuse guide (u4) has what a pixel gives off mixed in as
// NVIDIA's RTXPT does (RrGlowAlbedo): GBuffer0, as ClusteredLightingWithSSAO (A6E6A660) adds it to the scene.
#include "../twattila/rr_specular.hlsli"
#include "./rt_ibl.hlsli"

RWTexture2D<float4> u_diffuse_albedo : register(u0);
RWTexture2D<float4> u_specular_albedo : register(u1);
RWTexture2D<float4> u_normals : register(u2);
RWTexture2D<unorm float> u_roughness : register(u3);
RWTexture2D<float4> u_rr_diffuse_albedo : register(u4);  // unbound without Ray Reconstruction

Texture2D<float3> t_glow : register(t5);     // GBuffer0
Texture2D<float> t_exposure : register(t6);  // 1 x 1

cbuffer PerFrame : register(b1) {  // the game's
  float4 global_Data : packoffset(c7);
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= ibl_size.xy)) return;
  const IblSurface surface = ReadIblSurface(id.xy);
  // The scene light GBuffer0 stands for: x the exposure (0: 0.01), or as it is under the flags' bit 0, then none with global_Data.y.
  const int3 pixel = int3(id.xy, 0);
  const float exposure = t_exposure.Load(0);
  const bool unexposed = (uint(round(ibl_gbuffer3.Load(pixel).w * 255.f)) & 1u) != 0u;
  const float3 glow = t_glow.Load(pixel) * (unexposed ? ((global_Data.y == 0.f) ? 1.f : 0.f) : ((exposure == 0.f) ? 0.01f : exposure));
  if (!surface.lit) {
    const bool sky = ibl_linear_depth.Load(int3(id.xy, 0)) == 1.f;
    u_diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(sky ? 0.5f : 0.f, 0.f), 1.f);
    u_rr_diffuse_albedo[id.xy] = float4(sky ? (float3)0.5f : RrDiffuseAlbedo(RrGlowAlbedo(0.f, glow), 0.f), 1.f);
    u_specular_albedo[id.xy] = 0.f;
    u_normals[id.xy] = 0.f;
    u_roughness[id.xy] = sky ? 0.f : 1.f;
    return;
  }
  const float3 specular = saturate(surface.specular);
  const float3 diffuse = saturate(surface.diffuse);
  u_diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(diffuse, specular), 1.f);
  u_rr_diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(RrGlowAlbedo(diffuse, glow), specular), 1.f);
  u_specular_albedo[id.xy] = float4(specular, 1.f);
  u_normals[id.xy] = float4(surface.normal, 0.f);
  u_roughness[id.xy] = surface.roughness;
}
