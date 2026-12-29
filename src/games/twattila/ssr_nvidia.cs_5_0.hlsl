/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's screen-space reflections (ssr_nvidia.hlsli), the march: from every pixel but the sky one ray, its light x its
// weight and its confidence. Written from her method [NV: RTXPT 1.9.0 IntroSample/SSRPasses.hlsl:443-618]; her unused
// numbers (thickness, jitter) are left out. What differs, and why:
// - The depth is 1 / view depth (ssr_depth.cs) and the projection the game's own, with DLSS's jitter in it (hers leaves it
//   out, :390).
// - The light at a hit is hers (:573-609) in the game's terms: what the surface scatters is the game's lit picture there, which
//   has the sun and the torches too (KickstartRT README.md:18-19 takes the lit picture as well); what it mirrors of the
//   environment (:600-606) that picture does not hold yet, as this very pass lays it on afterwards: added, by the pass's own
//   environment and the strength it gets there: the game's factor (ssr01), or NVIDIA's (SsrNvidiaShine) with its many bounces, as her path
//   tracer has them at every hit [NV: BxDF.hlsli:305-307]; this sample alone leaves them out there (:607), 2 to 5 % of that shine on the
//   game's land. Water keeps the game's.
// - The ray leaves from a point 0.1 % of the distance off the surface along its normal, as every bounce of the same sample's
//   path tracer does [NV: IntroPathTracer.hlsl:384, SHaRCUpdate.hlsl:169], where hers here starts on it: asked at each cell's
//   far edge, a ray less than about 0.7 x as steep as the view "hits" the pixel beside it, though it leaves the surface; a
//   sea's waves send a third of their rays there.
// - A ray that ends on the sky has met nothing. Hers stops there at full confidence (past its vanishing point the ray's
//   1 / depth is below the sky's 0) and lights an empty G-buffer; so AMD (ffx_sssr.h FFX_SSSR_ValidateHit).
// - The game's haze lies on the way from the surface to the hit (ssr_haze.hlsli); hers has no fog.
// - Half size (g_buffers_scale): the texel's one full-size pixel (reflection_pixel.hlsli, her HalfToFullRes).
// - u1, under Ray Reconstruction (ssr_rr_hits_nvidia.cs): how far the hit is from the surface [NV: DLSS-RR Integration Guide
//   310.9.16 3.4.9: from the primary surface], and the confidence. The hit: what the depth holds there; the ray's own depth is up
//   to a pixel's step before or behind it.
cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 projection : packoffset(c5);
}

// ssr_nvidia.hpp MarchSettings.
cbuffer ssr_nvidia : register(b1)
{
  uint2 g_view_size;
  uint2 g_chain_size;
  float g_buffers_scale;
  uint g_frame;
  uint g_steps;
  int g_top_level;
  uint g_nvidia_shine;  // 1: Shine on Rough Surfaces at NVIDIA
}

Texture2D<float4> t_normal : register(t0);    // the world normal x 0.5 + 0.5, the gloss
Texture2D<float> t_pyramid : register(t1);    // 1 / view depth, each further level the nearest of 2 x 2 (0 the sky)
Texture2D<float4> t_light : register(t2);     // the lit picture
Texture2D<float4> t_material : register(t3);  // the specular colour, the material's flags in w
Texture2D<float4> t_colour : register(t4);    // its w: the reflectance
Texture2D<uint4> t_stencil : register(t7);    // 1: what the pass draws (not skin, whose material is no specular colour)
Texture2D<float2> t_hit_shine_table : register(t10);  // shine_table.cs
RWTexture2D<float4> t_rw_reflection : register(u0);
RWTexture2D<float2> t_rw_length : register(u1);

#include "./reflection_pixel.hlsli"
#include "./ssr_environment.hlsli"
#include "./ssr_haze.hlsli"
#include "./ssr_nvidia.hlsli"

static const float PI = 3.14159265358979f;

// Chris Wellons' hash (public domain, github.com/skeeto/hash-prospector issue 19).
uint Hash(uint value)
{
  value = (value ^ (value >> 16)) * 0x21F0AAADu;
  value = (value ^ (value >> 15)) * 0xF35A2D97u;
  return value ^ (value >> 15);
}

float UnitFloat(uint hash)
{
  return float(hash >> 8) / 16777216.f;
}

float3 ViewPosition(float2 uv, float inverse_depth)
{
  const float2 screen = uv * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float depth = 1.f / inverse_depth;
  return float3((screen.x - projection._m20) * depth / projection._m00, (screen.y - projection._m21) * depth / projection._m11,
                depth);
}

float2 ScreenPlace(float3 place)
{
  return (float2(place.x * projection._m00, place.y * projection._m11) / place.z + float2(projection._m20, projection._m21))
         * float2(0.5f, -0.5f) + 0.5f;
}

// A half vector around `normal`, of the GGX normals `to_eye` sees (Heitz 2018, "Sampling the GGX Distribution of Visible
// Normals"), without the outer 2 % of the lobe [NV: Donut brdf.hlsli ImportanceSampleGGX_VNDF, its ndf_trim 0.98], in Duff et
// al.'s basis (2017, "Building an Orthonormal Basis, Revisited").
float3 HalfVector(float3 to_eye, float3 normal, float alpha, float2 random)
{
  const float side = (normal.z >= 0.f) ? 1.f : -1.f;
  const float a = -1.f / (side + normal.z);
  const float b = normal.x * normal.y * a;
  const float3 tangent = float3(1.f + side * normal.x * normal.x * a, side * b, -side * normal.x);
  const float3 bitangent = float3(b, side + normal.y * normal.y * a, -normal.y);

  const float3 stretched = normalize(float3(alpha * dot(to_eye, tangent), alpha * dot(to_eye, bitangent), dot(to_eye, normal)));
  const float across = dot(stretched.xy, stretched.xy);
  const float3 first = (across > 0.f) ? (float3(-stretched.y, stretched.x, 0.f) / sqrt(across)) : float3(1.f, 0.f, 0.f);
  const float3 second = cross(stretched, first);
  const float radius = sqrt(0.98f * random.x);
  float2 disk = radius * float2(cos(2.f * PI * random.y), sin(2.f * PI * random.y));
  disk.y = lerp(sqrt(1.f - disk.x * disk.x), disk.y, 0.5f * (1.f + stretched.z));
  const float3 half_vector = disk.x * first + disk.y * second + sqrt(max(1.f - dot(disk, disk), 0.f)) * stretched;
  const float3 local = float3(alpha * half_vector.xy, max(half_vector.z, 0.f));
  return normalize(tangent * local.x + bitangent * local.y + normal * local.z);
}

// Smith's masking and shadowing over the masking alone (GGX, height-correlated): what a visible normal's ray weighs.
float RayWeight(float roughness, float n_dot_v, float n_dot_l)
{
  if (n_dot_l <= 0.f) return 0.f;
  const float alpha = max(roughness * roughness, 1e-4f);
  const float alpha_squared = alpha * alpha;
  const float view_root = sqrt(alpha_squared + (1.f - alpha_squared) * n_dot_v * n_dot_v);
  const float light_root = sqrt(alpha_squared + (1.f - alpha_squared) * n_dot_l * n_dot_l);
  return n_dot_l * (view_root + n_dot_v) / max(n_dot_v * light_root + n_dot_l * view_root, 1e-4f);
}

// Where the line from `start` along `along` (screen uv) leaves the cell it is in after `way`, of a grid of `cells`.
float CellEnd(float2 start, float2 along, float way, uint2 cells)
{
  const float2 place = start + along * way;
  const float2 edge = float2(uint2(place * cells) + ((along > 0.f) ? 1u : 0u)) / cells;
  const float2 left = (edge - place) / along;
  return way + min(left.x, left.y);
}

// How much of it a surface mirrors toward `to_viewer`: the same pass's factor, without its occlusion.
float Mirrored(float reflectance, float gloss, float3 normal, float3 to_viewer)
{
  const float facing_away = max(dot(reflect(-to_viewer, normal), -to_viewer), 0.f);
  return lerp(reflectance, saturate(60.f * reflectance), sqrt(cos(1.53938043f * (1.f - gloss))) * pow(facing_away, 10.f));
}

[numthreads(8, 8, 1)]
void main(uint2 texel : SV_DispatchThreadID)
{
  if (any(texel >= g_chain_size)) return;
  t_rw_reflection[texel] = 0.f;
  t_rw_length[texel] = 0.f;
  const uint2 pixel = ReflectionPixel(texel, g_buffers_scale, g_view_size);
  const float inverse_depth = t_pyramid.Load(int3(pixel, 0));
  if (inverse_depth <= 0.f) return;

  const float4 normal_gloss = t_normal.Load(int3(pixel, 0));
  const float3 normal = normalize(normal_gloss.xyz * 2.f - 1.f);
  // x 0.8: less rough, for the blur the chain adds [NV: :463].
  const float roughness = 0.8f * SsrNvidiaRoughness(normal_gloss.w, t_material.Load(int3(pixel, 0)).w);
  const float3 surface = ViewPosition((float2(pixel) + 0.5f) / g_view_size, inverse_depth);
  const float3x3 to_view = (float3x3)view;
  const float3 to_eye = -normalize(mul(to_view, surface));
  // White noise by pixel and frame [NV: IntroSampleCommon.hlsli:89-114].
  const uint frame_hash = Hash(g_frame);
  const uint first_hash =
      Hash(frame_hash ^ (Hash((pixel.x << 16) | pixel.y) + 0x9E3779B9u + (frame_hash << 6) + (frame_hash >> 2)));
  const float2 random = float2(UnitFloat(first_hash), UnitFloat(Hash(first_hash)));
  const float3 half_vector = HalfVector(to_eye, normal, max(roughness * roughness, 1e-3f), random);
  const float3 direction_world = reflect(-to_eye, half_vector);
  const float3 direction = mul(direction_world, to_view);
  if (direction.z < 0.f) return;  // back toward the eye

  // The ray's line on the screen (uv, 1 / view depth), through a second point 100 units on; it is followed past that point.
  const float3 start = surface + mul(normal, to_view) * max(1e-3f * length(surface), 1e-4f);
  const float2 start_uv = ScreenPlace(start);
  const float start_inverse_depth = 1.f / start.z;
  const float3 further = start + direction * 100.f;
  const float2 line_uv = ScreenPlace(further) - start_uv;
  const float line_length = length(line_uv);
  if (line_length < 0.001f) return;
  const float2 along = line_uv / line_length;
  const float further_inverse_depth = 1.f / further.z;

  // `way`: how far along the line, in uv, from the next pixel on. A ray nearer than all a cell holds at the cell's far edge
  // goes there and up a level, else down one; below level 0 it has hit.
  float way = CellEnd(start_uv, along, 0.f, g_view_size) + 0.5f / g_view_size.x;
  int level = 0;
  float over = 0.f;
  [loop]
  for (uint turn = 0u; turn < g_steps && level >= 0 && level <= g_top_level; ++turn)
  {
    const float2 place = start_uv + along * way;
    if (any(place < 0.f) || any(place >= 1.f)) break;
    const uint2 cells = g_view_size >> (uint)level;
    const float cell_end = CellEnd(start_uv, along, way, cells) + 0.0001f;
    const float ray = lerp(start_inverse_depth, further_inverse_depth, cell_end / line_length);
    over = ray - t_pyramid.Load(int3(uint2(place * cells), level));
    if (over >= 0.f)
    {
      way = cell_end;
      ++level;
    }
    else
    {
      over /= ray;
      --level;
    }
  }
  if (level >= 0) return;
  // Full on the surface, none 2 % of the depth behind it; none for a ray that hardly leaves the eye's distance.
  const float confidence = saturate(1.f + 50.f * over) * saturate(10.f * direction.z);
  const float2 hit_uv = start_uv + along * way;
  const uint2 hit_pixel = uint2(hit_uv * g_view_size);
  const float hit_inverse_depth = t_pyramid.Load(int3(hit_pixel, 0));
  if (!(confidence > 0.f) || hit_inverse_depth == 0.f) return;
  const float weight = RayWeight(roughness, saturate(dot(normal, to_eye)), saturate(dot(normal, direction_world)));
  const float3 hit = ViewPosition(hit_uv, hit_inverse_depth);
  const float3 hit_place = camera_position + mul(to_view, hit);
  float3 light = t_light.Load(int3(hit_pixel, 0)).rgb;
  [branch]
  if ((t_stencil.Load(int3(hit_pixel, 0)).y & 15u) == 1u)
  {
    const float4 hit_normal_gloss = t_normal.Load(int3(hit_pixel, 0));
    const float3 hit_normal = normalize(hit_normal_gloss.xyz * 2.f - 1.f);
    const float4 hit_material = t_material.Load(int3(hit_pixel, 0));
    const float hit_reflectance = t_colour.Load(int3(hit_pixel, 0)).w;
    // By the hit's own roughness, without the 0.8 the ray's was made with [NV: SSRPasses.hlsl:594-606].
    const float hit_roughness = SsrNvidiaRoughness(hit_normal_gloss.w, hit_material.w);
    const float3 environment = Environment(reflect(direction_world, hit_normal), hit_place, hit_roughness);
    [branch]
    if (g_nvidia_shine != 0u && !SsrNvidiaWater(hit_material.w))
    {
      light += environment
               * SsrNvidiaShine(t_hit_shine_table, s_linear_clamp, hit_reflectance * hit_material.rgb, dot(hit_normal, -direction_world), hit_roughness);
    }
    else
    {
      light += environment * Mirrored(hit_reflectance, hit_normal_gloss.w, hit_normal, -direction_world) * hit_material.rgb;
    }
  }
  light = ThroughHaze(light, camera_position + mul(to_view, start), hit_place);
  // max: also a not-a-number of the game's to 0, which the chain would spread.
  t_rw_reflection[texel] = float4(max(light, 0.f) * weight, confidence);
  t_rw_length[texel] = float2(length(hit - surface), confidence);
}
