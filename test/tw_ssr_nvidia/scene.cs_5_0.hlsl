/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// test/tw_ssr_nvidia: an analytic view as the game's G-buffer and as NVIDIA's shaders want it. Kinds 0 and 1:
// tw_sssr_hits' two scenes; kind 2: a floor (y 0) before a wall (z 60, y 0 to 40), sky above it; kind 3: the wall at z 600, the
// floor flat water with waves in its normal alone, folded up where a flat view's mirrored ray would go down, as the game's
// water shaders write it.
#include "../tw_sssr_hits/g1_scene.hlsli"

cbuffer scene : register(b1)
{
  row_major float4x4 g_to_world;  // the view matrix's inverse
  float4 g_lens;                  // the projection's _m00, _m11, _m20, _m21
  uint2 g_size;                   // the view
  float g_roughness;
  uint g_water;                   // 1: every surface is water
  float g_depth_at_infinity;      // the projection's _m22: 1 without a far plane
}

RWTexture2D<float4> t_rw_normal : register(u0);  // x 0.5 + 0.5, the gloss
RWTexture2D<float> t_rw_depth : register(u1);    // (1 - 1 / view z) x g_depth_at_infinity
RWTexture2D<float4> t_rw_light : register(u2);   // the pixel's own number + 1, 1
RWTexture2D<float4> t_rw_material : register(u3);
RWTexture2D<uint> t_rw_octahedral : register(u4);
RWTexture2D<float2> t_rw_roughness : register(u5);
RWTexture2D<uint2> t_rw_stencil : register(u6);

float2 SignOf(float2 value)
{
  return (value >= 0.f) ? 1.f : -1.f;
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  t_rw_normal[pixel] = float4(0.5f, 1.f, 0.5f, 0.f);
  t_rw_depth[pixel] = 1.f;
  t_rw_light[pixel] = float4(float2(pixel) + 1.f, 1.f, 1.f);
  t_rw_material[pixel] = float4(1.f, 1.f, 1.f, g_water ? (4.f / 255.f) : 0.f);
  t_rw_octahedral[pixel] = 0u;
  t_rw_roughness[pixel] = 0.f;
  t_rw_stencil[pixel] = 0u;
  if (any(pixel >= g_size)) return;
  const float2 screen = (float2(pixel) + 0.5f) / g_size * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 along = float3((screen - g_lens.zw) / g_lens.xy, 1.f);
  const float3 direction = mul(along, (float3x3)g_to_world);  // t is the view depth
  const float3 eye = g_to_world[3].xyz;
  Nearest nearest;
  if (g_kind >= 2u)
  {
    nearest.t = 1e30f;
    nearest.id = ID_SKY;
    nearest.normal = 0.f;
    const float wall = (((g_kind == 3u) ? 600.f : 60.f) - eye.z) / direction.z;
    const float height = eye.y + wall * direction.y;
    if (direction.y < 0.f)
    {
      nearest.t = -eye.y / direction.y;
      nearest.id = ID_WATER;
      nearest.normal = float3(0.f, 1.f, 0.f);
      if (g_kind == 3u)
      {
        const float2 place = eye.xz + nearest.t * direction.xz;
        const float2 slopes = 0.1f * cos(float2(dot(place, float2(1.3f, 0.7f)), dot(place, float2(-1.9f, 3.7f))));
        const float3 ray = normalize(direction);
        const float3 mirrored = reflect(ray, normalize(float3(-slopes.x, 1.f, -slopes.y)));
        nearest.normal = normalize(float3(mirrored.x, abs(mirrored.y), mirrored.z) - ray);
      }
    }
    if (wall > 0.f && wall < nearest.t && height >= 0.f && height <= 40.f)
    {
      nearest.t = wall;
      nearest.id = ID_BUILDING;
      nearest.normal = float3(0.f, 0.f, -1.f);
    }
  }
  else
  {
    nearest = TraceScene(eye, direction);
  }
  const float depth = (1.f - 1.f / nearest.t) * g_depth_at_infinity;
  if (nearest.id == ID_SKY || depth > 1.f) return;
  // The octahedral map in 2 x 16 bits [Cigolle et al. 2014], and what it reads back as: both shaders get that normal.
  float2 square = nearest.normal.xy / dot(abs(nearest.normal), 1.f);
  if (nearest.normal.z < 0.f) square = (1.f - abs(square.yx)) * SignOf(square);
  const uint2 packed = uint2(saturate(square * 0.5f + 0.5f) * 65534.f);
  const float2 read = saturate(float2(packed) / 65534.f) * 2.f - 1.f;
  float3 normal = float3(read, 1.f - abs(read.x) - abs(read.y));
  normal.xy -= SignOf(normal.xy) * max(-normal.z, 0.f);
  normal = normalize(normal);
  // The game's gloss maps hold 1 - roughness and are read through an sRGB view: the G-buffer has the decoded value. Hers takes
  // the stored one, worked back from it (the roughnesses here are under 1 - 0.04045).
  const float gloss = pow((1.f - g_roughness + 0.055f) / 1.055f, 2.4f);
  t_rw_normal[pixel] = float4(normal * 0.5f + 0.5f, gloss);
  t_rw_depth[pixel] = depth;
  t_rw_octahedral[pixel] = packed.x | (packed.y << 16);
  t_rw_roughness[pixel] = float2(g_water ? 0.0300061f : (1.f - (1.055f * pow(gloss, 1.f / 2.4f) - 0.055f)), 0.f);
  t_rw_stencil[pixel] = uint2(0u, 1u);
}
