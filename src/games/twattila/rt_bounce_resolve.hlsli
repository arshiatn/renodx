/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A host's own ray tracing shader (its ray_tracing.hpp; Expeditions: Rome's 0x7A1E0D49, Divinity 1's and 2's rt_bounce_resolve
// include this), not a game replacement registration: the ray-traced light bounce's resolve over frames. Each bounce texel (scale x
// scale render pixels, its centre's surface) keeps the light arriving there averaged over up to `frames` frames: last frame's where
// its camera saw the same surface (bilinear, each tap by itself), else this frame's alone. World positions in metres (the helper's).
// The same surface: NRD's test in our own words [NV: NRD REBLUR_TemporalAccumulation.cs.hlsl:205-262, Common.hlsli:271-277, :356-364,
// :605-608, Reblur.cpp:302, :357, InstanceImpl.cpp:466-468]: the tap's depth in last frame's view within about 1 % of the view's
// smaller side there, more on a surface seen flat while the camera hardly moves past it, and its normal not turned away. Each pixel's
// normal is the G-buffer's, as NRD takes it, kept for the next frame beside its place: a plane out of the depth runs from a thing one or two
// pixels wide to the wall behind it.
#include "./stored_float.hlsli"

Texture2D<float4> traced : register(t0);              // this frame's arriving light, the distance from the camera
Texture2D<float4> positions : register(t1);           // the render pixels' world positions (w: distance, 0 the sky)
Texture2D<float4> history : register(t2);             // last frame's resolve (a: its frames, 0: no light yet)
Texture2D<float4> history_positions : register(t3);   // its texels' surfaces (w: PackNormal, 0 the sky)
Texture2D<float4> normals : register(t4);             // the G-buffer's at the render pixels (BounceNormal)
RWTexture2D<float4> resolved : register(u0);
RWTexture2D<float4> resolved_positions : register(u1);

cbuffer resolve : register(b0) {
  float4 previous_view_projection[4];  // last frame's camera (rows acting on column vectors, without the jitter)
  float4 view_projection[4];           // this frame's
  uint4 sizes;                         // xy the bounce texels, zw the render size
  float4 settings;                     // x the most frames, y 1: last frame's resolve usable, z the render pixels per
                                       // texel each way (1, 2 or 4)
#if defined(BOUNCE_VIEW_NORMALS)
  float4 view[3];                      // the View's rows (its rotation in xyz)
#endif
};

// The world normal of a render pixel: Divinity 1 and 2 store it in the view, stereographic / 1.7777 (BOUNCE_VIEW_NORMALS; as their
// rt_bounce_apply), Expeditions in the world, x 0.5 + 0.5.
float3 BounceNormal(int2 pixel) {
#if defined(BOUNCE_VIEW_NORMALS)
  const float3 encoded = float3(normals[pixel].xy * 3.5554f - 1.7777f, 1.f);
  const float g = 2.f / dot(encoded, encoded);
  const float3 normal = float3(g * encoded.xy, g - 1.f);
  return normalize(normal.x * view[0].xyz + normal.y * view[1].xyz + normal.z * view[2].xyz);
#else
  return normalize(normals[pixel].xyz * 2.f - 1.f);
#endif
}

// Where a camera sees a place, in bounce texels: a whole number at the pixel whose surface the texel holds.
float2 TexelOf(float4 camera[4], float3 place) {
  const float4 world = float4(place, 1.f);
  const float2 uv = float2(dot(camera[0], world), dot(camera[1], world)) / dot(camera[3], world) * float2(.5f, -.5f) + .5f;
  return (uv * float2(sizes.zw) - .5f - float(uint(settings.z) / 2u)) / settings.z;
}

// The camera's own place: where clip x, y and w are all 0.
float3 EyeOf(float4 camera[4]) {
  const float3 across = cross(camera[1].xyz, camera[3].xyz);
  return -(camera[0].w * across + camera[1].w * cross(camera[3].xyz, camera[0].xyz) + camera[3].w * cross(camera[0].xyz, camera[1].xyz)) / dot(camera[0].xyz, across);
}

static const float3 EYE = EyeOf(view_projection);

// A direction as a whole number from 1 to 4095 x 4096 (a float holds each): an octahedron's two sides, 4095 steps each, the second
// one's times 4096 so that taking them apart rounds nothing.
float PackNormal(float3 normal) {
  const float2 plane = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  const float2 folded = (normal.z >= 0.f) ? plane : (1.f - abs(plane.yx)) * float2(plane.x >= 0.f ? 1.f : -1.f, plane.y >= 0.f ? 1.f : -1.f);
  const float2 steps = round((folded * .5f + .5f) * 4094.f);
  return 1.f + steps.x + 4096.f * steps.y;
}

float3 UnpackNormal(float packed) {
  const float row = floor(packed / 4096.f);
  const float2 folded = float2(packed - 1.f - 4096.f * row, row) / 4094.f * 2.f - 1.f;
  float3 normal = float3(folded, 1.f - abs(folded.x) - abs(folded.y));
  if (normal.z < 0.f) normal.xy = (1.f - abs(normal.yx)) * float2(normal.x >= 0.f ? 1.f : -1.f, normal.y >= 0.f ? 1.f : -1.f);
  return normalize(normal);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= sizes.xy)) return;
  const uint scale = uint(settings.z);
  const uint2 pixel = min(id.xy * scale + scale / 2u, sizes.zw - 1u);
  const float4 position = positions[pixel];
  if (position.w <= 0.f) {
    resolved_positions[id.xy] = 0.f;
    resolved[id.xy] = 0.f;
    return;
  }
  const float3 normal = BounceNormal(int2(pixel));
  resolved_positions[id.xy] = float4(position.xyz, PackNormal(normal));
  // Without a number: none this frame (kept, it would stay in the history; counted, the texel would begin dark).
  const bool arrived = all(isfinite(traced[id.xy].rgb));
  const float3 current = arrived ? traced[id.xy].rgb : 0.f;
  float4 kept = 0.f;
  float weights = 0.f;
  const float previous_depth = dot(previous_view_projection[3], float4(position.xyz, 1.f));
  if (settings.y > 0.f && previous_depth > 0.f) {
    const float2 texel = TexelOf(previous_view_projection, position.xyz);
    const float2 here = TexelOf(view_projection, position.xyz);
    // How far the camera's step moves the surface on screen (texels), a turn alone does not: seen by last frame's camera from here,
    // and by this frame's from there.
    const float3 step_back = EyeOf(previous_view_projection) - EYE;
    const float parallax = max(length(TexelOf(previous_view_projection, position.xyz + step_back) - texel),
                               length(TexelOf(view_projection, position.xyz - step_back) - here));
    // The jitter's change since last frame (texels): how far each frame's surface lies off its texel's middle.
    const float4 before = history_positions[id.xy];
    const float2 jitter_change = abs((here - float2(id.xy)) - ((before.w > 0.f) ? TexelOf(previous_view_projection, before.xyz) - float2(id.xy) : 0.f));
    const float share = .01f + (1.f + max(jitter_change.x, jitter_change.y)) / float(sizes.y);
    // The view's smaller side in metres at the surface's depth.
    const float side = 2.f * dot(view_projection[3], float4(position.xyz, 1.f)) / max(length(view_projection[0].xyz), length(view_projection[1].xyz));
    const float facing = lerp(abs(dot(normal, normalize(EYE - position.xyz))), 1.f, saturate(parallax / 30.f));
    // In last frame's view units (its w row's length: 100 where a game's own unit is the centimetre).
    const float apart = (side * saturate(share / max(.05f, facing)) - 1e-6f) * length(previous_view_projection[3].xyz);
    const float turned = cos(radians(89.f)) - .25f * saturate((.25f - parallax) / .25f);
    const int2 base = int2(floor(texel));
    const float2 blend = texel - float2(base);
    [unroll]
    for (int tap = 0; tap < 4; ++tap) {
      const int2 at = base + int2(tap & 1, tap >> 1);
      if (any(at < 0) || any(at >= int2(sizes.xy))) continue;
      const float4 surface = history_positions[at];
      const float4 light = history[at];
      if (surface.w <= 0.f || light.a <= 0.f || abs(dot(previous_view_projection[3], float4(surface.xyz, 1.f)) - previous_depth) > apart
          || dot(UnpackNormal(surface.w), normal) <= turned) {
        continue;
      }
      const float weight = ((tap & 1) != 0 ? blend.x : 1.f - blend.x) * ((tap >> 1) != 0 ? blend.y : 1.f - blend.y);
      kept += light * weight;
      weights += weight;
    }
  }
  // 1 / N up to the host's frame count [REF: SVGF, Falcor's SVGFReproject.ps.slang:216, :221].
  const float averaged = (weights > 1.0003477e-3f) ? kept.a / weights : 0.f;
  const float frames = arrived ? min(averaged + 1.f, settings.x) : averaged;
  const float3 previous = (weights > 1e-3f) ? kept.rgb / weights : current;
  resolved[id.xy] = NearestHalf(float4(arrived ? lerp(previous, current, 1.f / frames) : previous, frames));
}
