/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_AO_FILTER_HLSLI_
#define SRC_GAMES_TWATTILA_AO_FILTER_HLSLI_

// AO filter (ao_filter.hpp): Temporal Smoothing and the Denoiser for the games whose ambient occlusion ao_pass.hpp does
// not draw (Troy, Pharaoh, Warhammer I-III: their own passes and line sweeps), on the texture their sun light draws read,
// at the display's size: as Attila's (bitmask_ssao.hlsli BitmaskResolve / BitmaskDenoise), with each pixel's position
// from the sun draw's G-buffer depth (AO_FILTER_MS: multisampled, sample 0) and camera (in Attila's layout).
// AO_FILTER_TILE (Shogun 2): NVIDIA's filter and history (ao_denoise.hlsli) on the AO pass's own result, whose noise is their tile
// (AO_TILE_NOISE); without it the older smoothing on the game's texture, until each game's port.
// AO_FILTER_GAME_MOTION (its resolve): each pixel's own motion where the game or the add-on's redraws know it [NV: RTXPT
// AOTemporalUpscale.hlsl:91-99, a motion for every pixel and no clamp].
#include "./stored_float.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
#ifdef AO_FILTER_TILE
  float4x4 view_projection : packoffset(c9);
#endif
  float4x4 inv_view_projection : packoffset(c21);
#ifdef AO_FILTER_TILE
  float2 camera_jitter : packoffset(c28.y);  // on the clip position over w (the host's CameraRun; Attila's has nothing there)
#endif
}

cbuffer previous_camera : register(b1)
{
  float3 previous_camera_position : packoffset(c0);
  float4x4 previous_view_projection : packoffset(c9);
#ifdef AO_FILTER_TILE
  float2 previous_camera_jitter : packoffset(c28.y);
#endif
}

cbuffer ao_filter_settings : register(b2)
{
  float2 g_filter_size;          // the 3D image's (DLSS: the top-left corner of the textures; else the display's)
  float2 g_filter_inverse_size;
  float g_filter_history;        // 1: last frame's history is there (Temporal Smoothing)
  float g_filter_edge_fix;       // 1: Temporal Edge Fix
  float g_filter_denoise;        // 1: the Denoiser (else the resolve's result as it is)
  float g_filter_scale;          // AO_FILTER_TILE: the 3D image's size over the AO's (1 or 2)
  float2 g_filter_texture_inverse_size;  // the textures' (the display's)
  float2 g_filter_padding2;
}

SamplerState s_linear_clamp : register(s0);
Texture2D<float4> t_game_ao : register(t0);   // the game's (any size: read as its sun draws read it); AO_FILTER_TILE: none
#ifdef AO_FILTER_MS
Texture2DMS<float> t_depth : register(t1);
#else
Texture2D<float> t_depth : register(t1);
#endif
Texture2D<float4> t_history : register(t2);   // the resolve: last frame's history; the denoise: this frame's
RWTexture2D<float4> u_output : register(u0);  // the resolve: this frame's history; the denoise: the sun draws' AO
#ifdef AO_FILTER_TILE
Texture2D<float2> t_ao : register(t3);        // the AO and its distance: the pass's for the denoise, the denoise's for the resolve
RWTexture2D<float2> u_history : register(u1);  // the resolve: this frame's history (u0 the sun draws' AO, the denoise's the filtered AO)
RWTexture2D<unorm float> u_game_ao : register(u2);  // the resolve: the game's own target (R8), for its readers after the sun draws
#endif
#ifdef AO_FILTER_GAME_MOTION
#include "./motion.hlsli"
Texture2D<float2> t_game_velocity : register(t4);  // the game's G-buffer: rendered pixels, this frame minus last, y up, no jitter
Texture2D<float4> t_game_flags : register(t5);     // its flags x 255 in alpha; unbound (0) where the velocity is not there
Texture2D<uint2> t_object_motion : register(t6);   // object_motion.hpp's redraws (MotionTexel); unbound: none
#endif

float FilterDepth(int2 texel)
{
#ifdef AO_FILTER_MS
  return t_depth.Load(texel, 0);
#else
  return t_depth.Load(int3(texel, 0));
#endif
}

#ifdef AO_FILTER_SUN_MAPPING
// The sun draw's own (Warhammer III): below full size the AO has its own overscan.
cbuffer cb_ssao : register(b3)
{
  float warscape_3d_overscan;
  float ssao_overscan;
}
#endif

// Where the game's AO texture holds the pixel.
float2 FilterUv(int2 pixel)
{
  const float2 uv = (float2(pixel) + 0.5f) * g_filter_texture_inverse_size;
#ifdef AO_FILTER_SUN_MAPPING
  return uv * (ssao_overscan / warscape_3d_overscan);
#else
  return uv;
#endif
}

// The world position at a pixel of the 3D image.
float3 FilterWorld(int2 pixel)
{
  const float2 uv = (float2(pixel) + 0.5f) * g_filter_inverse_size;
  const float4 world = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), FilterDepth(pixel), 1.f), inv_view_projection);
  return world.xyz / world.w;
}

// Its distance from the camera, 0 for the sky.
float FilterDistance(float3 world)
{
  const float distance = length(world - camera_position);
  return (distance > 1.0002959e-3f && distance < 6e4f) ? distance : 0.f;
}

#ifdef AO_FILTER_TILE
#define AO_LOAD(texel) t_ao.Load(int3(texel, 0))
#define AO_HISTORY_LOAD(texel) t_history.Load(int3(texel, 0)).xy
#include "./ao_denoise.hlsli"

int2 FilterViewTexels()
{
  return int2(ceil(g_filter_size / g_filter_scale));
}

// The Denoiser, before the history: GTAO's 4 x 4 filter [NV: RTXPT AOSpatialPass.hlsl:36-83].
void FilterDenoise(int2 texel)
{
  if (any(texel >= FilterViewTexels())) return;
  u_output[texel] = float4(AoSpatialFilter(texel, FilterViewTexels()), 0.f, 0.f);
}

#ifdef AO_FILTER_GAME_MOTION
// The pixel's own motion in RTXPT's form (pixels, last minus this frame, y down). False: only the camera's is known.
bool FilterOwnMotion(int2 pixel, inout float2 motion)
{
  const uint2 redrawn = t_object_motion.Load(int3(pixel, 0));
  if (MotionTexelWritten(redrawn) && MotionDepthMatches(MotionTexelDepth(redrawn), FilterDepth(pixel))) {
    motion = MotionTexelMotion(redrawn);
    return true;
  }
  // 1: lit, 4: wrote its velocity. Banner plates (0xAF424ECB) set 4 alone and write none (what was drawn behind them, or 0, stands there).
  if ((uint(round(t_game_flags.Load(int3(pixel, 0)).w * 255.f)) & 5u) != 5u) return false;
  const float2 velocity = t_game_velocity.Load(int3(pixel, 0));
  motion = float2(-velocity.x, velocity.y);
  return true;
}
#endif

// The history and the upsample in one, at every pixel; the AO texel's own pixel writes the next history too [NV: RTXPT
// AOTemporalUpscale.hlsl:33-185]. Into the sun draws' AO and into the game's own target, which its other draws read (NVIDIA's goes
// into the G-buffer, so every light reads one AO: AOTemporalUpscale.hlsl:166-172).
void FilterResolve(int2 pixel)
{
  const int2 size = int2(g_filter_size);
  if (any(pixel >= size)) return;
  const float3 world = FilterWorld(pixel);
  const float distance = FilterDistance(world);
  float value = 1.f;
  [branch]
  if (distance > 0.f) {
    // Where the point was, by both frames' cameras without their jitter [NV: AOTemporalUpscale.hlsl:96-99, its motion vectors].
    // Behind the last camera: motion 0 as NVIDIA's. `precise`: both projections rounded alike.
    precise const float4 now = mul(float4(world, 1.f), view_projection);
    precise const float4 before = mul(float4(world, 1.f), previous_view_projection);
    precise float2 motion = 0.f;
    if (before.w > 0.f) {
      motion = ((before.xy / before.w - previous_camera_jitter) - (now.xy / now.w - camera_jitter)) * float2(0.5f, -0.5f) * g_filter_size;
    }
    bool own_motion = false;
#ifdef AO_FILTER_GAME_MOTION
    own_motion = FilterOwnMotion(pixel, motion);
#endif
    AoHistoryPoint history;
    history.valid = g_filter_history != 0.f && all(isfinite(motion));
    history.previous_point = pixel + 0.5f + motion;
    // [OURS OP-257: the game's velocity and the redraws hold no change of depth; NVIDIA's is motionVec.z]
    history.expected = length(world - previous_camera_position);
    history.clamped = !own_motion;  // [OURS OP-079, OP-078: held where nothing says how the pixel moved (ao_denoise.hlsli AoHistoryClamp)]
    value = AoAccumulate(pixel + 0.5f, distance, g_filter_scale, size, FilterViewTexels(), history);
  }
  u_output[pixel] = value;
  u_game_ao[pixel] = value;
  const int2 texel = pixel / int(g_filter_scale);
  if (all(pixel == AoPixelOf(texel, g_filter_scale, size))) u_history[texel] = NearestHalf(float4(value, distance, 0.f, 0.f)).xy;
}
#else
// Temporal Smoothing: the game's AO at the pixel (as its sun draws read it) and the last frames' at this point (moved with
// the camera, bilinear from the 4 history texels around it, each only if it held the same surface: its distance from
// the camera then within 5%), held within this frame's 3 x 3 of the same surface (mean +- 1.5 x their spread, at least
// 0.05), frames counted (newly seen spots average their first frames evenly, then 95% history); the Edge Fix as
// Attila's. Without history this frame's. Into this frame's history: the result, its distance, the frames.
// Sources and numbers: BitmaskResolve's (bitmask_ssao.hlsli), as [OURS] there, until these games' ports.
void FilterResolve(int2 pixel)
{
  const int2 size = int2(g_filter_size);
  if (any(pixel >= size)) return;
  const float3 world = FilterWorld(pixel);
  const float distance = FilterDistance(world);
  const float current = t_game_ao.SampleLevel(s_linear_clamp, FilterUv(pixel), 0).x;
  if (!(distance > 0.f)) {
    u_output[pixel] = float4(current, 0.f, 1.f, 0.f);
    return;
  }
  float value = current;
  float frames = 0.f;
  const float4 clip = mul(float4(world, 1.f), previous_view_projection);
  [branch]
  if (g_filter_history != 0.f && clip.w > 0.f) {
    float3 moments = 0.f;  // count, sum, sum of squares
    [unroll]
    for (int y = -1; y <= 1; ++y) {
      [unroll]
      for (int x = -1; x <= 1; ++x) {
        const int2 neighbour = clamp(pixel + int2(x, y), 0, size - 1);
        const float other = FilterDistance(FilterWorld(neighbour));
        const float ao = t_game_ao.SampleLevel(s_linear_clamp, FilterUv(neighbour), 0).x;
        if (abs(other - distance) < 0.049997132f * distance) moments += float3(1.f, ao, ao * ao);
      }
    }
    const float mean = moments.y / moments.x;
    const float spread = sqrt(max(moments.z / moments.x - mean * mean, 0.f));
    const float2 coordinate = (clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f) * g_filter_size - 0.5f;
    const int2 base = int2(floor(coordinate));
    const float2 blend = coordinate - base;
    const float expected = length(world - previous_camera_position);
    const bool edge = (g_filter_edge_fix != 0.f) && (moments.x < 9.f);
    const float tolerance = edge ? 0.02f : 0.05f;
    float3 sum = 0.f;  // result, frames, weight
    float3 nearest = 0.f;
    float nearest_weight = 0.f;
    [unroll]
    for (int corner = 0; corner < 4; ++corner) {
      const int2 offset = int2(corner & 1, corner >> 1);
      const int2 texel = base + offset;
      const float3 previous = t_history.Load(int3(clamp(texel, 0, size - 1), 0)).xyz;
      const float2 weights = (offset == 1) ? blend : (1.f - blend);
      const float weight = all(texel == clamp(texel, 0, size - 1)) ? weights.x * weights.y : 0.f;
      const bool same = abs(previous.y - expected) < tolerance * expected;
      sum += float3(previous.xz, 1.f) * (same ? weight : 0.f);
      [flatten]
      if (same && weight > nearest_weight) {
        nearest = float3(previous.xz, 1.f);
        nearest_weight = weight;
      }
    }
    if (edge && nearest_weight > 0.f) sum = nearest;
    [flatten]
    if (sum.z > 0.010000235f) {
      float width = 1.f;
      if (moments.x >= 5.f) {
        width = max(1.5f * spread, 0.05f);
      } else if (edge) {
        width = 0.2f;
      }
      const float held = clamp(sum.x / sum.z, mean - width, mean + width);
      frames = sum.y / sum.z * saturate(2.f * sum.z);
      value = lerp(current, held, min(frames / (frames + 1.f), 0.95f));
    }
  }
  u_output[pixel] = NearestHalf(float4(value, distance, min(frames + 1.f, 32.f), 0.f));
}

// The Denoiser [OURS: as Attila's BitmaskDenoise, until these games' ports]: this frame's history around the pixel by
// binomial weights, only where its distance is within 3% of this one's. Into the sun draws' AO: the result where the game's
// has its AO, the game's other channels kept.
void FilterDenoise(int2 pixel)
{
  const int2 size = int2(g_filter_size);
  if (any(pixel >= size)) return;
  const float4 game = t_game_ao.SampleLevel(s_linear_clamp, FilterUv(pixel), 0);
  const float2 center = t_history.Load(int3(pixel, 0)).xy;
  float value = center.x;
  [branch]
  if (g_filter_denoise != 0.f && center.y > 0.f) {
    static const float BINOMIAL[5] = {1.f, 4.f, 6.f, 4.f, 1.f};
    float2 sum = 0.f;
    [unroll]
    for (int y = -2; y <= 2; ++y) {
      [unroll]
      for (int x = -2; x <= 2; ++x) {
        const float2 other = t_history.Load(int3(clamp(pixel + int2(x, y), 0, size - 1), 0)).xy;
        const float alike = saturate(1.f - abs(other.y - center.y) / (0.03f * center.y));
        sum += float2(other.x, 1.f) * (BINOMIAL[x + 2] * BINOMIAL[y + 2] * ((other.y > 0.f) ? alike : 0.f));
      }
    }
    value = sum.x / sum.y;
  }
  u_output[pixel] = float4(value, game.yzw);
}
#endif

#endif  // SRC_GAMES_TWATTILA_AO_FILTER_HLSLI_
