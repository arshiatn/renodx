/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray tracing's G-buffer guides (ray_tracing.hpp; the helper's reflections and paths and Ray Reconstruction read them)
// from Ryse's G-buffer as the tiled lighting (cs 0x897232B5) decodes it. World normals; the linear roughness of its
// lights' GGX highlight, (1 - 0.7 gloss)^3 (its alpha is that squared, a^2 = (1 - 0.7 gloss)^12 in its bytes: DLSS-RR
// guide 3.4.4's linear roughness; ray_tracing.hpp traces the same lobe, Squared Lobe), the gloss the specular's x; the
// diffuse colour (squared); the specular albedo from the specular colour (luma y, chroma zw - 0.5, none on translucent
// surfaces: the normal's w past 0.504; squared), roughness and view (DLSS-RR guide 3.4.2, twattila/rr_specular.hlsli).
// The sky: the guide's own values (3.4.1-3.4.4: diffuse 0.5, specular, normals and roughness 0). Its constants are the
// tiled lighting's own (b0). Translucent surfaces: the sun lights them turned from it too (material_id.hlsli).
#include "../twattila/material_id.hlsli"
#include "../twattila/rr_specular.hlsli"

cbuffer PerBatch : register(b0) {
  float4 frustum_top_left;  // the far plane's corners from the camera (world)
  float4 frustum_bottom_left;
  float4 camera_position;
  float4 projection_parameters;
  float4 toward_sun;
  float4 ssdo_parameters;
  float4 frustum_top_right;
  float4 screen_size;  // width, height, 1 / width, 1 / height
};

Texture2D<float4> normal_texture : register(t0);
Texture2D<float4> specular_texture : register(t1);
Texture2D<float4> diffuse_texture : register(t2);
Texture2D<float> depth_texture : register(t3);  // linear depth / far
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint width, height;
  normal_texture.GetDimensions(width, height);
  if (id.x >= width || id.y >= height) return;
  // The sky as 0x52C5E004 finds it.
  const float depth = depth_texture[id.xy];
  if (!(depth > 0.f && depth < 0.999f)) {
    diffuse_albedo[id.xy] = float4(0.5f, 0.5f, 0.5f, 1.f);
    specular_albedo[id.xy] = float4(0.f, 0.f, 0.f, 1.f);
    normals[id.xy] = 0.f;
    roughness[id.xy] = 0.f;
    return;
  }
  const float4 normal = normal_texture[id.xy] * 2.f - 1.f;
  const float4 specular = specular_texture[id.xy];
  const bool translucent = normal.w > 0.00787401572f;
  const float2 chroma = translucent ? 0.f : specular.zw - 0.5f;
  const float3 specular_colour = float3(specular.y + 1.402f * chroma.y, specular.y - 0.3441f * chroma.x - 0.7141f * chroma.y,
                                        specular.y + 1.772f * chroma.x);
  const float3 diffuse = diffuse_texture[id.xy].rgb;
  const float3 world_normal = (dot(normal.xyz, normal.xyz) > 0.f) ? normalize(normal.xyz) : 0.f;
  const float gloss_term = 1.f - 0.7f * specular.x;
  const float linear_roughness = gloss_term * gloss_term * gloss_term;
  const float2 uv = (float2(id.xy) + 0.5f) * screen_size.zw;
  const float3 from_camera = frustum_top_left.xyz + uv.x * (frustum_top_right.xyz - frustum_top_left.xyz)
                             + uv.y * (frustum_bottom_left.xyz - frustum_top_left.xyz);
  const float3 reflectance = RrSpecularAlbedo(specular_colour * specular_colour, linear_roughness, dot(world_normal, -normalize(from_camera)));
  diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(diffuse * diffuse, reflectance), 1.f);
  specular_albedo[id.xy] = float4(reflectance, 1.f);
  normals[id.xy] = float4(world_normal, translucent ? GUIDE_LIT_BEHIND : 0.f);
  roughness[id.xy] = linear_roughness;
}
