/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's own rays without colour in tests.cpp's made scenes with grass (Grass in Ray Tracing, R-2509).
#if defined(PROBE_FOG)
#define main FogMain
#include "../../src/games/twattila/dlaa_helper/rt_fog.cs_6_5.hlsl"
#undef main
#else
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_light_tiles.hlsli"
#if defined(PROBE_DI)
#include "../../src/games/twattila/dlaa_helper/rt_di_surface.hlsli"
#else
#include "../../src/games/twattila/dlaa_helper/rt_lights.hlsli"
#endif
#endif

#if defined(PROBE_LIST) || defined(PROBE_DI) || defined(PROBE_FOG)
RWTexture2D<float4> probe_answers : register(u0, space9);

// Whether the torch lights[0] reaches a place in the air half a metre before it: by the light list's ray, RTXDI's or the fog's.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  const float3 at = lights[0].xyz + float3(((float)id.x - 3.5f) * 0.01f, ((float)id.y - 3.5f) * 0.01f, 0.5f);
#if defined(PROBE_LIST)
  const bool reaches = LightRayReaches(0u, at, false, id.xy, 0u, NO_DRAWN_FACE);
#elif defined(PROBE_DI)
  const bool reaches = DiVisible(at, lights[0].xyz, NO_DRAWN_FACE);
#else
  const bool reaches = any(FogLightAt(at, 0.5f) > 0.f);
#endif
  probe_answers[id.xy] = float4(reaches ? 1.f : 0.f, 0.f, 0.f, 1.f);
}
#else
static const uint BLADES = 9u;
static const uint DIM_PROBE = 60u << 12;
static const float LAMP_AWAY = 4.f;

cbuffer Blades : register(b0, space9) {
  float4 blade_middle[BLADES];  // w: half its width
  float4 blade_side[BLADES];    // the unit normal; w: half its height
};
RWTexture2D<uint> probe_counts : register(u0, space9);  // a row a blade: rays to a torch, those whose first hit is the blade they left; the same for the ambient

// Every texel a place on a blade as it is drawn, and a ray to a lamp 4 m away and one of the ambient's from it.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  SceneRayFlags();
  const uint blade = id.x % BLADES;
  const float3 normal = blade_side[blade].xyz;
  const float3 across = normalize(cross(float3(0.f, 1.f, 0.f), normal));
  const uint4 key = uint4(id.xy, frame, DIM_PROBE);
  const float3 place = blade_middle[blade].xyz + across * (blade_middle[blade].w * (2.f * Random(key) - 1.f))
                       + float3(0.f, blade_side[blade].w * (2.f * Random(key + uint4(0u, 0u, 0u, 1u)) - 1.f), 0.f);
  DrawnFace face = NO_DRAWN_FACE;
  face.normal = (dot(normal, place) < 0.f) ? normal : -normal;  // the side the camera sees
  face.plant = true;
  const float up = 2.f * Random(key + uint4(0u, 0u, 0u, 2u)) - 1.f;
  const float turn = 6.2831853f * Random(key + uint4(0u, 0u, 0u, 3u));
  const float3 to_lamp = float3(sqrt(1.f - up * up) * cos(turn), up, sqrt(1.f - up * up) * sin(turn));
  RayDesc ray;
  ray.Origin = LightRayStart(place, face, to_lamp);
  ray.Direction = to_lamp;
  ray.TMin = RayBegin(face, SHADE_RAY_OFFSET);
  ray.TMax = LAMP_AWAY;
  TRACE_NEAREST_REACHING(lamp, ray, SceneRays())
  ray.Direction = CosineDirection(float3(0.f, 1.f, 0.f), Random(key + uint4(0u, 0u, 0u, 4u)), Random(key + uint4(0u, 0u, 0u, 5u)));
  ray.Origin = RayStart(place, face, ray.Direction);
  ray.TMin = RayBegin(face, AMBIENT_RAY_TMIN);
  TRACE_NEAREST_REACHING(sky, ray, SceneRays())
  uint before;
  InterlockedAdd(probe_counts[uint2(0u, blade)], 1u, before);
  if (lamp.CommittedStatus() == COMMITTED_TRIANGLE_HIT && lamp.CommittedInstanceID() == blade) InterlockedAdd(probe_counts[uint2(1u, blade)], 1u, before);
  if (sky.CommittedStatus() == COMMITTED_TRIANGLE_HIT && sky.CommittedInstanceID() == blade) InterlockedAdd(probe_counts[uint2(2u, blade)], 1u, before);
}
#endif
