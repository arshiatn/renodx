/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Private ray tracing shader (ray_tracing.hpp), not a game replacement registration: the helper's G-buffer guides (its
// reflections and paths and Ray Reconstruction read them) from Unreal 4.23's G-buffer at the sun's deferred light draw, at
// the render pixels: diffuse albedo (base colour x (1 - metallic)), specular albedo (F0 = 0.08 x specular toward the base
// colour with metallic, through NVIDIA's EnvBRDFApprox2 at the pixel's N.V), world normals and roughness (Unreal's GGX
// alpha is its square: the guide's linear roughness). Sky and unlit pixels: the guide's sky values (DLSS-RR integration
// guide 310.9.16, 3.4.1-3.4.4: diffuse 0.5, specular 0, normal 0, roughness 0). Two-sided foliage: the rays' sun also scales the light
// through it (0x7A1E0D45), so it gets a ray turned from the sun too (material_id.hlsli). Skin, wax, hair and eyes keep the game's
// shadow maps for that light; what the rays scale there ends at N.L = 0.
#include "../twattila/material_id.hlsli"
#include "../twattila/rr_specular.hlsli"

Texture2D<float4> gbuffer_a : register(t0);  // world normal x 0.5 + 0.5
Texture2D<float4> gbuffer_b : register(t1);  // metallic, specular, roughness, shading model | flags << 4 (/ 255)
Texture2D<float4> gbuffer_c : register(t2);  // base colour (its sRGB view: linear)
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);

static const uint TWO_SIDED_FOLIAGE = 6u;  // Unreal 4.23's shading model

cbuffer guides : register(b0) {
  float4 world_to_view[3];  // View.TranslatedWorldToView's rows (a rotation for directions)
  float2 projection;        // View.ViewToClip _m00, _m11
  uint2 render_size;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= render_size)) return;
  const float3 world = gbuffer_a[id.xy].xyz * 2.f - 1.f;
  const float4 surface = gbuffer_b[id.xy];
  const uint shading_model = uint(round(surface.a * 255.f)) & 15u;
  if (shading_model == 0u || !(dot(world, world) > 0.f)) {
    diffuse_albedo[id.xy] = float4(0.5f, 0.5f, 0.5f, 1.f);
    specular_albedo[id.xy] = float4(0.f, 0.f, 0.f, 1.f);
    normals[id.xy] = 0.f;
    roughness[id.xy] = 0.f;
    return;
  }
  const float3 base = gbuffer_c[id.xy].rgb;
  const float3 normal = normalize(world);
  // N.V with the pixel's view ray (view x right, y up, z forward).
  const float2 ndc = (float2(id.xy) + 0.5f) / float2(render_size) * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 view_normal = normal.x * world_to_view[0].xyz + normal.y * world_to_view[1].xyz + normal.z * world_to_view[2].xyz;
  const float n_dot_v = saturate(dot(view_normal, -normalize(float3(ndc / projection, 1.f))));
  const float3 specular = RrSpecularAlbedo(lerp(0.08f * surface.g, base, surface.r), surface.b, n_dot_v);
  diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(base * (1.f - surface.r), specular), 1.f);
  specular_albedo[id.xy] = float4(specular, 1.f);
  normals[id.xy] = float4(normal, (shading_model == TWO_SIDED_FOLIAGE) ? GUIDE_LIT_BEHIND : 0.f);
  roughness[id.xy] = surface.b;
}
