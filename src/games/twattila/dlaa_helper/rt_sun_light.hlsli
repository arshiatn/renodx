/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun as a light of the direct-light memory (R-2545): a point of its disk from the memory's uv, the solid ray (RTXDI's
// RAB_GetConservativeVisibility) and the exact ray of one point (V, its colour and the smoke). SunPixelAt and SunSeen are
// the function form of rt_sun_pixel.hlsli's text: a change there belongs here too, and test/tw_rt_sun_light/sun_seen_cs.hlsl
// compares the two at every pixel. Not shared text: that file has to compile to the bytes it has (its "Deviation U2").
// For ONE ray a pixel, all points of the disk from the pixel's one place: with Ray Tracing at Output Resolution rt_sun_pixel
// starts each of its rays from a place of its own.
// Its includer has rt_scene.hlsli, rt_camera.hlsli and rt_sun.hlsli first and has called SceneRayFlags().

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_

// The direction to the point `uv` of the sun's disk around `centre`, evenly over it: rt_sun_pixel.hlsli's.
float3 SunLightPoint(float3 centre, float2 uv) {
  return (sun_cone > 0.f) ? normalize(centre + DiskPoint(centre, sun_cone, uv)) : centre;
}

// What a pixel's sun rays take (their start: rt_camera.hlsli PixelSunStart).
struct SunPixel {
  float4 position;  // StartPlace's
  float3 normal;  // the depth's, at the pixel's drawn place
  uint sheet;  // the cloth or sail it shows, with Banners Without Self-Shadows (NO_SHEET)
  bool near_grass;
};

SunPixel SunPixelAt(int2 pixel, float4 position, bool near_grass) {
  SunPixel result;
  result.position = StartPlace(position);
  result.normal = SurfaceNormal(pixel, position);
  result.sheet = NO_SHEET;
  result.near_grass = near_grass;
  if ((flags & SHEETS_UNSELFED) != 0u) {
    const float offset = SurfaceOffset(position.w);
    const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
    RayDesc shown;
    shown.Origin = position.xyz + to_camera * (2.f * offset);
    shown.Direction = -to_camera;
    shown.TMin = 0.f;
    shown.TMax = 4.f * offset;
    TRACE_SURFACE(query, shown)
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
      const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
      if (((records[record].z >> 16) & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN) result.sheet = record;
    }
  }
  return result;
}

// Whether a solid thing the ray met blocks the exact ray wholly. `record_flags`: the met record's.
bool SunBlocks(uint record_flags, float met) {
  if ((flags & LEAF_LIGHT) != 0u) return (record_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (record_flags & RECORD_GRASS) != 0u;
  // Without Light Through Leaves only the pixel's own banner lets the sun through (SunRay's `sheet`). The memory does not
  // know which one that was, so near the start every banner counts as it.
  return (flags & SHEETS_UNSELFED) == 0u || met >= SHEET_SELF_REACH || (record_flags & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) != RECORD_THIN;
}

// The solid ray: no only where the exact ray from the same start (PixelSunStart) would be blocked wholly. One gap, the exact
// ray's: SunRay goes on 1 cm past each cloth or swaying leaf, so it can pass a solid plate right behind one; this ray is
// blocked there, as the sun is (sun_seen_cs.hlsl counts those pixels apart).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_VisibilityTest.hlsli, over
// RAB_GetConservativeVisibility: "if unsure, assume the light is visible"; its rays leave out see-through and cut-out things by
// instance mask. Here swaying leaves and soldiers' cloth share an instance, so one mask, with solids (rt_d3d12.hpp, the units'
// instance): the met thing's record decides [NV: RTX Remix shaders\rtx\algorithm\visibility.slangh:46-300, by the met surface's
// material].
// CONTROL_SUN_SOLID_ALL (tests): the torches' solid ray, cloth and leaves block. CONTROL_SUN_SOLID_MASK (tests): the leaves'
// instances left out, the records not asked. Both must fail A-8c.
// `last` (LAST_SCENE_PASS alone): the same ray in the last trace's scene, by that trace's records [NV: RTX Remix's two branches,
// shaders\rtx\algorithm\visibility.slangh:390-405; a met surface of the last scene by its own record there, :50-82].
#if defined(LAST_SCENE_PASS)
bool SunSeenConservative(float3 origin, float3 direction, bool last = false) {
#define SUN_SOLID_TRACE(query)                                           \
  if (last) {                                                            \
    query.TraceRayInline(scene_previous, RAY_FLAG_NONE, instances, ray); \
  } else {                                                               \
    query.TraceRayInline(scene, RAY_FLAG_NONE, instances, ray);          \
  }
#define SUN_SOLID_FLAGS(record) ((last ? records_last[record].z : records[record].z) >> 16)
#else
bool SunSeenConservative(float3 origin, float3 direction) {
#define SUN_SOLID_TRACE(query) query.TraceRayInline(scene, RAY_FLAG_NONE, instances, ray);
#define SUN_SOLID_FLAGS(record) (records[record].z >> 16)
#endif
#if defined(CONTROL_SUN_SOLID_ALL)
  const uint instances = NO_GRASS_SMOKE;
#else
  const uint instances = ((flags & LEAF_LIGHT) != 0u) ? (NO_GRASS_SMOKE & NO_LEAVES) : NO_GRASS_SMOKE;
#endif
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
#if defined(LAST_SCENE_PASS)
  if (last) ray.Origin -= trace_step.xyz;  // that scene stands from its own trace's eye (0: none)
#endif
  {
    SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) solid;
    SUN_SOLID_TRACE(solid)
    solid.Proceed();
    if (solid.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return true;
#if defined(CONTROL_SUN_SOLID_ALL) || defined(CONTROL_SUN_SOLID_MASK)
    return false;
#else
    if (SunBlocks(SUN_SOLID_FLAGS(solid.CommittedInstanceID() + solid.CommittedGeometryIndex()), solid.CommittedRayT())) return false;
#endif
  }
  // A thing that lets light through was met first: the nearest one each time, as SunRay steps.
  [loop]
  for (uint layer = 0u; layer < THIN_HITS; ++layer) {
    SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) nearest;
    SUN_SOLID_TRACE(nearest)
    nearest.Proceed();
    if (nearest.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return true;
    const float met = nearest.CommittedRayT();
    if (SunBlocks(SUN_SOLID_FLAGS(nearest.CommittedInstanceID() + nearest.CommittedGeometryIndex()), met)) return false;
    if (met + 0.01f >= ray.TMax) return true;
    ray.TMin = met + 0.01f;
  }
  return true;
}
#undef SUN_SOLID_TRACE
#undef SUN_SOLID_FLAGS

// The exact ray of one point of the disk from `start` (PixelSunStart, or the start the memory keeps for the pixel): V (leaves,
// cloth, grass, smoke) and, with Coloured Shadows, `colour`, the colour the light took on its way (1: none). `smoke`: the
// smoke's part of V.
float SunSeen(SunPixel pixel, float3 start, float3 direction, out float3 colour, out float smoke) {
  colour = 1.f;
  smoke = 1.f;
  sun_tint = 1.f;
  float seen = SunRay(start, direction, NO_GRASS_SMOKE, ((flags & SHEETS_UNSELFED) != 0u) ? pixel.sheet : NO_SHEET).x;
  colour = sun_tint;
  if (seen > 0.f && pixel.near_grass) {
    RayDesc ray;
    ray.Origin = start;
    ray.Direction = direction;
    ray.TMin = min(GRASS_SELF_SURFACE_OFFSETS * SurfaceOffset(StartDistance(pixel.position)), GRASS_SELF_REACH);
    ray.TMax = min(GRASS_SHADOW_HEIGHT / max(direction.y, 1.0001413e-3f), GRASS_SHADOW_REACH);
    SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) grass;
    grass.TraceRayInline(scene, scene_ray_flags, GRASS, ray);
    uint candidates = 0u;
    while (grass.Proceed()) {
      if (++candidates > MAX_CANDIDATES) {
        grass.Abort();
      } else if (CANDIDATE_PASSES(grass)) {
        grass.CommitNonOpaqueTriangleHit();
      }
    }
    if (grass.CommittedStatus() == COMMITTED_TRIANGLE_HIT) seen = 0.f;
  }
  if (seen > 0.f) smoke = SmokeTransmittance(start, direction, 1.0e4f, 8u << ((flags >> SMOKE_QUALITY_SHIFT) & 3u));
  return seen * smoke;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_
