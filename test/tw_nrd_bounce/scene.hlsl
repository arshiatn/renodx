/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The picture of tests.cpp: a floor, a wall of bright and dark tiles, a box and the sky over the wall, as Attila's G-buffer holds a
// surface, and what NRD must be told of it (judge). Included with the folder of light_bounce.hlsli and NRD's shaders.
#include "light_bounce.hlsli"
#include "motion.hlsli"
#include "NRD.hlsli"

cbuffer Scene : register(b0) {
  float4 now_rows[3];   // clip x, y, w of a world place, without the jitter
  float4 last_rows[3];  // last frame's
  uint flat_wall;       // 1: a wall 10 m before the camera alone, facing it
  uint own_further;     // 1: the second band also went DRAWN_FURTHER toward the camera; 0: it stood
  uint walks;           // 1: the box is a soldier who walks, the one thing with a motion of its own (part W)
  float walked;         // metres the box stands to the right of its place
  float walk_step;      // of them since the last frame
}

// Three bands so wide from the left have a motion of their own over the depth they were drawn at (object_motion.hpp Targets): the first drawn
// again, the second in the game's own draw, the third there too, but not known (motion.hlsli MotionWord): the camera's stands.
static const int OWN_COLUMNS = 64;
static const float2 OWN_MOTION = float2(3.f, -2.f);
static const float2 DRAWN_MOTION = float2(-5.f, 4.f);
static const float DRAWN_FURTHER = 0.75f;  // metres further from the camera it was (own_further)

// How much further from the camera a place of the world was last frame.
float FurtherBefore(float3 place) { return dot(float4(place, 1.f), last_rows[2]) - dot(float4(place, 1.f), now_rows[2]); }

struct Surface {
  float3 place;
  float3 normal;
  float3 light;
  bool sky;
  bool box;
};

Surface SurfaceAt(int2 pixel) {
  const float3 seen = BounceViewPositionAt(pixel, 0.5f);
  const float3 way = mul(seen / seen.z, (float3x3)inv_view);
  float nearest = 1.e9f;
  Surface surface = (Surface)0;
  if (flat_wall != 0u) {
    nearest = 10.f;
    surface.normal = -float3(inv_view._m20, inv_view._m21, inv_view._m22);
    surface.light = 1.f;
  } else {
    if (way.y < 0.f) {
      nearest = -camera_position.y / way.y;
      surface.normal = float3(0.f, 1.f, 0.f);
      surface.light = 0.05f;
    }
    const float wall = (14.f - camera_position.z) / way.z;
    const float3 wall_place = camera_position + wall * way;
    if (wall > 0.f && wall < nearest && wall_place.y < 5.f) {
      nearest = wall;
      surface.normal = float3(0.f, 0.f, -1.f);
      surface.light = ((int(floor(wall_place.x)) + int(floor(wall_place.y))) & 1) ? float3(2.f, 1.f, 0.5f) : float3(0.1f, 0.2f, 0.3f);
    }
    const float3 low = (float3(0.5f + walked, 0.f, 7.f) - camera_position) / way;
    const float3 high = (float3(2.5f + walked, 2.f, 9.f) - camera_position) / way;
    const float3 enters = min(low, high);
    const float3 leaves = max(low, high);
    const float enter = max(max(enters.x, enters.y), enters.z);
    if (enter > 0.f && enter < min(min(leaves.x, leaves.y), leaves.z) && enter < nearest) {
      nearest = enter;
      surface.normal = float3(enters.x == enter, enters.y == enter, enters.z == enter) * -sign(way);
      surface.light = float3(0.2f, 0.6f, 0.2f);
      surface.box = true;
    }
  }
  surface.sky = nearest > 1.e8f;
  surface.place = camera_position + nearest * way;
  return surface;
}

float DepthOf(Surface surface) {
  const float4 clip = mul(float4(surface.place, 1.f), view_projection);
  return surface.sky ? 1.f : (clip.z / clip.w);
}

// Pixels from where the place `now` is drawn to where its surface was drawn last frame, then at the place `last`.
float2 Moved(float4 now, float4 last) {
  const float3 to = float3(dot(now, now_rows[0]), dot(now, now_rows[1]), dot(now, now_rows[2]));
  const float3 from = float3(dot(last, last_rows[0]), dot(last, last_rows[1]), dot(last, last_rows[2]));
  return (from.xy / from.z - to.xy / to.z) * float2(0.5f, -0.5f) * BounceViewportSize();
}

struct Drawn {
  float4 light : SV_Target0;    // R11G11B10_FLOAT
  float4 normal : SV_Target1;   // channel 1
  float depth : SV_Target2;     // channel 4
  uint2 stencil : SV_Target3;   // R8G8_UINT, material_id.hpp Stencil's
  uint2 motion : SV_Target4;    // object_motion.hpp Targets redrawn
  float4 drawn_motion : SV_Target5;  // its drawn_motion, R32G32B32A32_FLOAT
  float drawn_depth : SV_Target6;    // its drawn_depth, R32_FLOAT
};

Drawn draw(float4 position : SV_Position) {
  const int2 pixel = int2(position.xy);
  const Surface surface = SurfaceAt(pixel);
  Drawn drawn;
  drawn.depth = DepthOf(surface);
  drawn.light = float4(surface.sky ? 5.f : surface.light, 0.f);
  drawn.normal = float4(surface.normal * 0.5f + 0.5f, 0.f);
  drawn.stencil = uint2(0u, 0x10u * ((uint(pixel.x) / 16u) % 3u));
  const int band = surface.sky ? 3 : int(uint(pixel.x) / uint(OWN_COLUMNS));
  drawn.motion = (band == 0) ? MotionTexel(OWN_MOTION, drawn.depth) : 0u;
  drawn.drawn_motion = (band == 1 || band == 2) ? float4(DRAWN_MOTION, own_further ? DRAWN_FURTHER : FurtherBefore(surface.place), 0.f) : 0.f;
  drawn.drawn_depth = (band == 1) ? drawn.depth : ((band == 2) ? -drawn.depth : 0.f);
  if (walks != 0u) {
    drawn.stencil = uint2(0u, surface.box ? 0x20u : 0u);
    drawn.motion = 0u;
    drawn.drawn_motion = surface.box ? float4(Moved(float4(surface.place, 1.f), float4(surface.place - float3(walk_step, 0.f, 0.f), 1.f)),
                                              FurtherBefore(surface.place) - (walk_step * last_rows[2].x), 0.f) : 0.f;
    drawn.drawn_depth = surface.box ? drawn.depth : 0.f;
  }
  return drawn;
}

Texture2D<float4> t_taken : register(t3);
Texture2D<float4> t_given : register(t4);
Texture2D<float4> t_given_last : register(t5);

// Added up over frames (parts Q and W): NRD's input light and its output, that one's square and its step since the last frame.
float4 watch(float4 position : SV_Position) : SV_Target0 {
  const int3 texel = int3(position.xy, 0);
  const float given = t_given.Load(texel).x;
  return float4(t_taken.Load(texel).x, given, given * given, abs(given - t_given_last.Load(texel).x));
}

Texture2D<float> t_view_z : register(t0);
Texture2D<float4> t_normal_roughness : register(t1);
Texture2D<float4> t_motion : register(t2);
RWTexture2D<float4> judged : register(u0);
RWTexture2D<float4> judged_further : register(u1);

// What light_bounce_nrd_guides wrote against this picture's own surface at the texel's top-left pixel: x the view depth's error (its
// share), y the normal's (1 - cosine), z the material id's, w the motion's in texels. Negative x: the sky, rightly told. And of the
// motion's z, the view depth's change: x its error in metres, y its size.
[numthreads(8, 8, 1)]
void judge(uint3 id : SV_DispatchThreadID) {
  const int2 pixel = int2(id.xy) * (int)LB.scale;
  judged_further[id.xy] = 0.f;
  if (any(pixel >= int2(BounceViewportSize()))) return;
  const Surface surface = SurfaceAt(pixel);
  if (surface.sky) {
    judged[id.xy] = (t_view_z[id.xy] == 1.0e7f && all(t_motion[id.xy].xy == 0.f)) ? float4(-1.f, 0.f, 0.f, 0.f) : 1.f;
    return;
  }
  const float4 place = float4(surface.place, 1.f);
  float2 moved = Moved(place, place);
  // The first band's is drawn again, a form without the third channel: 0 (no host has both).
  float further = FurtherBefore(surface.place);
  if (pixel.x < 2 * OWN_COLUMNS) {
    moved = (pixel.x < OWN_COLUMNS) ? OWN_MOTION : DRAWN_MOTION;
    further = (pixel.x < OWN_COLUMNS) ? 0.f : (own_further ? DRAWN_FURTHER : further);
  }
  judged_further[id.xy] = float4(abs(t_motion[id.xy].z - further), abs(t_motion[id.xy].z), 0.f, 0.f);
  float material;
  const float3 normal = NRD_FrontEnd_UnpackNormalAndRoughness(t_normal_roughness[id.xy], material).xyz;
  const uint mark = (uint(pixel.x) / 16u) % 3u;
  judged[id.xy] = float4(abs(t_view_z[id.xy] / dot(place, now_rows[2]) - 1.f), 1.f - dot(normal, surface.normal), abs(material - ((mark == 0u) ? 0.f : (mark + 1.f))),
                         length(t_motion[id.xy].xy - moved / LB.scale));
}
