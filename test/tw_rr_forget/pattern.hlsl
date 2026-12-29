/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tw_rr_forget's wall (tests.cpp): one ray a pixel on ten squares that change, or don't, at one frame.
#include "../tw_rr_wall.hlsli"

cbuffer Frame : register(b0) {
  uint2 size;         // the inputs'
  float2 jitter;      // render pixels
  uint frame;
  uint seed;
  uint changed_from;  // the frame from which on the squares 1 to 4, 9 and 10 stand in their new state
  uint marked_at;     // the frame of the squares' marks
  float mark;         // the mask's value there
  float mark_shift;   // planted fault: the marks this far to the right
  float motion_sign;  // 1; planted fault: -1
  float old_left;     // of the squares 1, 2 and 4: how much of the old texture their new state truly shows (arm p1: 0.2)
};

static const float SLIDE = 3.f;  // the squares 7 and 8, a frame

// [OURS] Upright to TextureA's waves: over whole waves the two and a flat colour are orthogonal, so tests.cpp measures each alone.
float3 TextureB(float2 place) { return lerp(float3(0.45f, 0.20f, 0.15f), float3(0.15f, 0.08f, 0.05f), 0.5f + 0.5f * sin(place.y * (2.f * PI / 12.f))); }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  const float2 place = WallPlace(id.xy, size.x, jitter);
  float2 inside;
  const uint square = SquareAt(place, inside);
  const bool changed = frame >= changed_from;
  const float2 slid = (square == 7u || square == 8u) ? float2(place.x - SLIDE * frame, place.y) : place;

  float3 shown = TextureA(slid);
  float3 guide = shown;
  float metres = 20.f;
  float3 normal = float3(0.f, 0.f, -1.f);
  float rough = 0.9f;
  if (changed && square >= 1u && square <= 4u) {
    shown = (square == 3u) ? TextureB(place) : lerp(TextureB(place), TextureA(place), old_left);
    if (square != 3u) guide = shown;
    if (square == 2u || square == 4u) normal = float3(0.6427876f, 0.f, -0.7660444f);  // 40 degrees
    if (square == 2u) rough = 0.3f;
    if (square == 4u) metres = 14.f;
  }
  if (square >= 9u) {
    // [OURS] So faint, or so sparsely lit, that one frame alone can not tell a half-wave from noise: only a history holds the picture.
    const float wave = sin((changed ? place.y : place.x) * (2.f * PI / 24.f));
    guide = 0.3f;
    shown = 0.3f * (1.f + ((square == 9u) ? 0.075f * OUTPUT_WIDTH / size.x : 0.55f) * wave);
  }
  const float random = Random(id.xy, frame, seed, 0u).x;
  color[id.xy] = float4(shown * ((square == 10u) ? SparseRay(random) : OneRay(random)), 1.f);
  depth[id.xy] = HardwareDepth(metres);
  motion[id.xy] = float2((square == 8u) ? -SLIDE * motion_sign * (size.x / OUTPUT_WIDTH) : 0.f, 0.f);  // where it was, from where it is
  diffuse_albedo[id.xy] = guide;
  specular_albedo[id.xy] = 0.04f;
  normals[id.xy] = float4(normal, 0.f);
  roughness[id.xy] = rough;
  float2 unused;
  const uint marked = SquareAt(float2(place.x - mark_shift, place.y), unused);
  extra[id.xy] = ((((marked >= 1u && marked <= 5u) || marked >= 9u) && frame == marked_at) || (marked == 7u && frame >= marked_at)) ? mark : 0.f;
}
