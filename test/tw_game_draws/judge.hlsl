/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's two kernels (its top says what they are for): RASTER draws a recorded frame's own triangles again with where
// each vertex was a frame earlier; else the motion under test as the add-on itself reads it (motion.hlsli ObjectMotionAt).
#ifdef RASTER

Buffer<float4> now_clip : register(t0);     // the game's vertex shader's SV_Position, a vertex each
Buffer<float4> before_clip : register(t1);  // the same vertex's a frame earlier
Buffer<uint> words : register(t2);          // an instance each: 2 its earlier self is sure, 1 not
Texture2D<float> scene : register(t3);      // the recorded depth

cbuffer draw : register(b0)
{
  uint first_vertex;
  uint vertices;  // of one instance
  uint first_instance;
  uint unused;
  float4 viewport;  // x, y, width, height
  float4 jitter;    // xy this frame's, zw the last one's, clip per w
};

struct Corner {
  float4 position : SV_Position;
  float4 before : BEFORE;
  float now_w : NOW;
  nointerpolation uint instance : INSTANCE;
};

struct Texel {
  float4 motion : SV_Target0;  // the motion and its negative: blended with MIN, two surfaces at one place show
  float4 place : SV_Target1;   // w now, w then less it
  uint instance : SV_Target2;  // its number + 1
  float word : SV_Target3;     // MIN
};

Corner vertex_main(uint id : SV_VertexID)
{
  Corner corner;
  corner.position = now_clip[first_vertex + id];
  corner.before = before_clip[first_vertex + id];
  corner.now_w = corner.position.w;
  corner.instance = first_instance + (id / vertices);
  return corner;
}

Texel pixel_main(Corner corner)
{
  // One and a half steps of the 24-bit depth: the triangle is the one the game's own draw left there.
  if (abs(corner.position.z - scene.Load(int3(corner.position.xy, 0))) > 1.5f / 16777216.f) discard;
  const float2 now = ((corner.position.xy - viewport.xy) / viewport.zw * 2.f - 1.f) * float2(1.f, -1.f) - jitter.xy;
  const float2 before = corner.before.xy / corner.before.w - jitter.zw;
  const float2 motion = (before - now) * float2(0.5f, -0.5f) * viewport.zw;
  Texel texel;
  texel.motion = float4(motion, -motion);
  texel.place = float4(corner.now_w, corner.before.w - corner.now_w, 0.f, 0.f);
  texel.instance = corner.instance + 1u;
  // Behind the last camera there is no motion to be right about (motion.hlsli MotionPixels: 0).
  texel.word = (corner.before.w <= 0.f) ? 1.f : float(words[corner.instance]);
  return texel;
}

#else

#include "motion.hlsli"

Texture2D<uint2> redrawn : register(t0);
Texture2D<float2> drawn_motion : register(t1);
Texture2D<float> drawn_depth : register(t2);
Texture2D<float> scene : register(t3);
RWTexture2D<float4> given : register(u0);  // the motion, its word

[numthreads(8, 8, 1)]
void compute_main(uint3 id : SV_DispatchThreadID)
{
  float2 motion;
  const uint word = ObjectMotionAt(redrawn, drawn_motion, drawn_depth, int2(id.xy), scene.Load(int3(id.xy, 0)), motion);
  given[id.xy] = float4(motion, float(word), 0.f);
}

#endif
