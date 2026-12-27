/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A pixel of the battle sea (motion_sea.hlsli's mark in the depth's target, its resting place from the eye in the motion's) gets
// its motion: from where this frame's drawn surface has that water to where last frame's had it, and its depth back. Every other
// pixel is handed on. What is written goes into the other pair of targets, as soldier_pixels.cs's. The motion's third channel is how
// much further from the camera the water was, as there; the depth's second channel is
// the view depth while rays are traced (object_motion.hpp drawn_depth_format), a target with one channel drops it.
#include "./motion_past.hlsli"
#include "./motion_sea.hlsli"

Texture2D<float4> sea_rests : register(t0);
Texture2D<float2> sea_marks : register(t1);
Buffer<float4> sea_now : register(t2);   // motion_sea_places.cs's, this frame's
Buffer<float4> sea_then : register(t3);  // and last frame's
RWTexture2D<float4> sea_motion : register(u0);
RWTexture2D<float2> sea_depth : register(u1);

// motion_draw.x: the grid's spokes, .y: its rings (vertex: spoke x rings + ring; every spoke's first is the middle). Spoke s points
// (sin, cos)(2 pi s / spokes) along x and z; the triangles of a spoke's ring k: (s, k) (s, k + 1) (s + 1, k + 1) and
// (s, k) (s + 1, k + 1) (s + 1, k), the second not at the middle.
float2 SeaRest(Buffer<float4> places, uint vertex)
{
  return places[vertex * 2u + 1u].xy - motion_eye.xz;
}

// The drawn surface's place (from the eye) at a resting place (from the eye), in the triangle that holds it; false: outside the grid.
// [OURS OP-236: RTX Mega Geometry's sample evaluates its surface from a formula there; here only the game's vertices exist, so the
// triangle is found by the grid's law.]
bool SeaPlace(Buffer<float4> places, float2 rest, out float4 place)
{
  const float turn = 6.28318531f;
  const uint spokes = motion_draw.x;
  const uint rings = motion_draw.y;
  const float2 middle = SeaRest(places, 0u);
  const float2 from = rest - middle;
  float at = atan2(from.x, from.y) * (float(spokes) / turn);
  if (at < 0.f) at += float(spokes);
  const uint spoke = min((uint)at, spokes - 1u);
  const uint next = (spoke + 1u == spokes) ? 0u : spoke + 1u;
  // How far out along the sector's middle line, in rings: a ring is straight between two spokes.
  float2 line_out;
  sincos((float(spoke) + 0.5f) * (turn / float(spokes)), line_out.x, line_out.y);
  const float out_at = dot(from, line_out) / cos(0.5f * turn / float(spokes));
  uint ring = 0u;
  uint above = rings - 1u;
  // The radii are spoke 0's (it points along z), the same table in every frame.
  [loop]
  for (uint step = 0u; step < 12u && above - ring > 1u; ++step) {
    const uint half_way = (ring + above) >> 1;
    if (SeaRest(places, half_way).y - middle.y <= out_at) {
      ring = half_way;
    } else {
      above = half_way;
    }
  }
  const uint first = spoke * rings + ring;
  const uint far_next = next * rings + ring + 1u;
  uint3 corners = uint3(first, first + 1u, far_next);
  float3 weights = 0.f;
  [loop]
  for (uint half_cell = 0u; half_cell < 2u; ++half_cell) {
    const float2 a = SeaRest(places, corners.x);
    const float2 ab = SeaRest(places, corners.y) - a;
    const float2 ac = SeaRest(places, corners.z) - a;
    const float2 ap = rest - a;
    const float area = ab.x * ac.y - ab.y * ac.x;
    const float b = (ap.x * ac.y - ap.y * ac.x) / area;
    const float c = (ab.x * ap.y - ab.y * ap.x) / area;
    weights = float3(1.f - b - c, b, c);
    if (half_cell == 1u || ring == 0u || b >= 0.f) break;
    corners = uint3(first, far_next, far_next - 1u);
  }
  precise const float3 sum = weights.x * (places[corners.x * 2u].xyz - motion_eye.xyz) + weights.y * (places[corners.y * 2u].xyz - motion_eye.xyz)
                             + weights.z * (places[corners.z * 2u].xyz - motion_eye.xyz);
  place = float4(sum, 1.f);
  return all(weights >= -0.01f);
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  const float2 mark = sea_marks[pixel];
  const float4 written = sea_rests[pixel];
  [branch]
  if (mark.x > -MOTION_SEA_MARK || mark.x < MOTION_SEA_LAST) {
    sea_motion[pixel] = written;
    sea_depth[pixel] = mark;
  } else {
    const float depth = -mark.x - MOTION_SEA_MARK;
    float4 now;
    float4 then;
    const bool known = SeaPlace(sea_now, written.xy, now) && SeaPlace(sea_then, written.xy, then);
    if (!known) then = now;
    precise const float4 current = MotionClip(motion_current, now);
    precise const float4 previous = MotionClip(motion_previous, then);
    precise const float2 motion = (previous.xy / previous.w - current.xy / current.w) * float2(0.5f, -0.5f) * motion_times.zw;
    precise const float further = previous.w - current.w;
    // Behind last frame's camera: none on the screen, as dxbc.hpp's AddMotionTargets.
    sea_motion[pixel] = float4((previous.w > 0.f && all(isfinite(motion))) ? motion : 0.f, further, 0.f);
    sea_depth[pixel] = float2(known ? depth : -depth, mark.y);
  }
}
