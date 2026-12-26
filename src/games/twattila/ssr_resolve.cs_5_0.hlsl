/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Screen-space reflections' resolve (ssr_hiz.hpp, after the game's reflection draw, on the hierarchical march's
// output): the pixels not traced this frame (Reflection Rays Half / Quarter, t1.y -1) filled from the traced ones
// around them (by depth), then with the Reflection Denoiser every reflection blended with the last frame's: its history
// read where the reflected point was (the surface plus the reflection's length along the view ray, the mirror image a
// flat reflection shows; a miss: far away), kept inside this frame's colours around it (from traced pixels), so the
// water's reflections stop flickering without trailing. Pixels the draw left alone (t1.y -2) pass through. Into u0.
// With TW_SSR_SCENE_PIXEL (ssr_resolve_scene_pixel.cs, for a host whose reflection draw takes them so) a texel of the game's
// half-size pass has the depth and the position of the one scene pixel it stands for (reflection_pixel.hlsli); without it
// the scene's depth is read at the texel's own number, a place half way to the top left.
cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 projection : packoffset(c5);
  float4x4 inv_view_projection : packoffset(c21);
}

// The last frame's camera_VS_PS (a copy).
cbuffer previous_camera : register(b1)
{
  float4x4 previous_view_projection : packoffset(c9);
}

cbuffer ssr_resolve : register(b2)
{
  float2 g_size;           // the view's (DLSS below 100%: the render size, the top-left of the targets)
  float2 g_inverse_size;
  float g_denoise;         // 1: blended with the history
  float g_reset;           // 1: no history (the first frame, a new size)
  float g_history_weight;  // the history's share
  float g_from_eye;        // 1: the two below (ssr_hiz.hpp: anti_aliasing.hpp HistoryCamerasNow), else b0's and b1's
  float2 g_texture_inverse_size;  // 1 / the targets' size
  float2 g_depth_size;            // the view's in t2 (TW_SSR_SCENE_PIXEL)
  // For places from this frame's eye [NV: Streamline sl_matrix_helpers.h:135-170]: this frame's inverse and the last
  // frame's rows, each with its jitter (as the depth and the history were drawn).
  float4x4 g_inverse_view_projection;
  float4x4 g_previous_view_projection;
}

Texture2D<float4> t_reflection : register(t0);  // this frame's (a copy of the draw's target)
Texture2D<float2> t_hit : register(t1);         // the reflected distance, the confidence (-1 not traced, -2 not drawn)
Texture2D<float> t_depth : register(t2);        // the scene's (the draw's t3)
Texture2D<float4> t_history : register(t3);     // the last frame's result
SamplerState s_linear : register(s0);
RWTexture2D<float4> t_rw_result : register(u0);

#ifdef TW_SSR_SCENE_PIXEL
#include "./reflection_pixel.hlsli"
uint2 DepthPixel(uint2 texel)
{
  return ReflectionPixel(texel, g_size.x / g_depth_size.x, g_depth_size);
}
#else
uint2 DepthPixel(uint2 texel)
{
  return texel;
}
#endif

float Distance(float depth)
{
  return projection._m32 / (depth - projection._m22);
}

// The group's 8 x 8 pixels and a texel around them (clamped to the view, as the 3 x 3 below reads them), read once per
// group: the colour and the raw depth (rgb, a) and the hit's y (< -0.5: not traced). [OFFICIAL: Microsoft
// DirectX-Graphics-Samples MiniEngine BlurCS.hlsl (MIT): an 8 x 8 group caches its texels plus a border in groupshared
// memory before filtering] [OURS: 8 x 8 + a 1-texel border for the 3 x 3, its order kept, so the result is the same to
// the bit] The depth, not its Distance: the 3 x 3 computes Distance(depth) - distance in one expression as before, so a
// driver may fuse it the same way (the 5090 matched the base to the bit with the inline form; a stored distance made
// 2.06M fill pixels differ).
static const uint TILE = 10;
groupshared float4 tile_color_depth[TILE * TILE];
groupshared float tile_traced[TILE * TILE];

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 group : SV_GroupID, uint2 local : SV_GroupThreadID,
          uint index : SV_GroupIndex)
{
  // A group past the view (DLSS below 100%: the dispatch covers the whole target) does nothing; the same for all its
  // threads, so before the barrier.
  if (any(float2(group * 8u) >= g_size)) return;
  [unroll]
  for (uint at = index; at < TILE * TILE; at += 64u)
  {
    const int2 texel = clamp(int2(group * 8u) - 1 + int2(at % TILE, at / TILE), 0, int2(g_size) - 1);
    tile_traced[at] = t_hit.Load(int3(texel, 0)).y;
    tile_color_depth[at] = float4(t_reflection.Load(int3(texel, 0)).rgb, t_depth.Load(int3(DepthPixel(texel), 0)));
  }
  GroupMemoryBarrierWithGroupSync();

  if (any(float2(pixel) >= g_size)) return;
  const float2 hit = t_hit.Load(int3(pixel, 0));
  float3 current = tile_color_depth[(local.y + 1) * TILE + local.x + 1].rgb;
  if (hit.y < -1.5f)
  {
    t_rw_result[pixel] = float4(current, 1.f);
    return;
  }
  const float depth = t_depth.Load(int3(DepthPixel(pixel), 0));
  const float distance = Distance(depth);

  // The traced pixels around: the fill (by depth) and the colours the history is kept inside.
  float3 filled = 0.f;
  float filled_weight = 0.f;
  float3 low = 1e9f;
  float3 high = -1e9f;
  [unroll]
  for (int y = -1; y <= 1; ++y)
  {
    [unroll]
    for (int x = -1; x <= 1; ++x)
    {
      const uint at = (local.y + 1 + y) * TILE + local.x + 1 + x;
      if (tile_traced[at] < -0.5f) continue;
      const float3 color = tile_color_depth[at].rgb;
      const float weight = exp(-abs(Distance(tile_color_depth[at].a) - distance) / (0.04998788f * distance + 0.1f));
      filled += color * weight;
      filled_weight += weight;
      low = min(low, color);
      high = max(high, color);
    }
  }
  if (hit.y < -0.5f && filled_weight > 0.f) current = filled / filled_weight;
  if (g_denoise == 0.f || filled_weight == 0.f)
  {
    t_rw_result[pixel] = float4(current, 1.f);
    return;
  }
  low = min(low, current);
  high = max(high, current);

  // Where the reflected point was last frame, from this frame's eye where the host gives it (float32 from the map's origin
  // rounds it by 0.13 pixels on average, V16).
#ifdef TW_SSR_SCENE_PIXEL
  const float2 uv = (float2(DepthPixel(pixel)) + 0.5f) / g_depth_size;
#else
  const float2 uv = (float2(pixel) + 0.5f) * g_inverse_size;
#endif
  const bool from_eye = g_from_eye != 0.f;
  const float4 ndc = float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f);
  float4 world = mul(ndc, from_eye ? g_inverse_view_projection : inv_view_projection);
  world /= world.w;
  const float3 view_ray = normalize(world.xyz - (from_eye ? 0.f : camera_position));
  const float reflected = (hit.y > 0.f) ? hit.x : 1000.f;
  const float4 before = mul(float4(world.xyz + view_ray * reflected, 1.f), from_eye ? g_previous_view_projection : previous_view_projection);
  float2 history_uv = before.xy / before.w * float2(0.5f, -0.5f) + 0.5f;
#ifdef TW_SSR_SCENE_PIXEL
  // The history holds texels, whose centre is not that pixel's: the pixel's way, from the texel's centre.
  history_uv += (float2(pixel) + 0.5f) * g_inverse_size - uv;
#endif
  const bool valid = g_reset == 0.f && before.w > 0.f && all(history_uv >= 0.f) && all(history_uv <= 1.f);
  // Within the frame's part of the texture: below 100 % the texels past g_size hold no frame.
  const float3 history = clamp(
      t_history.SampleLevel(s_linear, clamp(history_uv * g_size, 0.5f, g_size - 0.5f) * g_texture_inverse_size, 0).rgb, low, high);
  t_rw_result[pixel] = float4(lerp(current, history, valid ? g_history_weight : 0.f), 1.f);
}
