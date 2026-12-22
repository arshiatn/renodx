/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun as a light of the direct-light memory (R-2545): a point of its disk from the memory's uv, the solid ray (RTXDI's
// RAB_GetConservativeVisibility) and the exact ray of one point (V, its colour and the smoke). SunPixelAt, SunStart and SunSeen
// are the function form of rt_sun_pixel.hlsli's text: a change there belongs here too, and
// test/tw_rt_sun_light/sun_seen_cs.hlsl compares the two at every pixel. Not shared text: that file has to compile to the
// bytes it has (its "Deviation U2").
// For ONE ray a pixel, all points of the disk from the pixel's one place: with Ray Tracing at Output Resolution rt_sun_pixel
// starts each of its rays from a place of its own.
// Its includer has rt_scene.hlsli, rt_camera.hlsli and rt_sun.hlsli first and has called SceneRayFlags().

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_

// The direction to the point `uv` of the sun's disk, evenly over it: rt_sun_pixel.hlsli's.
float3 SunLightPoint(float2 uv) {
  const float3 centre = sun[uint2(0, 0)].xyz;
  return (sun_cone > 0.f) ? normalize(centre + DiskPoint(centre, sun_cone, uv)) : centre;
}

// What a pixel's sun rays start from.
struct SunPixel {
  float3 position;
  float offset;
  float3 origin;
  float3 normal;     // the depth's, or the triangle's where edge-on (`exact`)
  uint sheet;        // the cloth or sail it shows (NO_SHEET)
  bool planar;
  bool exact;
  bool sun_side;     // turned away, asked as a surface turned to the sun is
  bool turned_away;  // by OccludedSolid from behind itself: whatever is solid, cloth too, blocks wholly
  bool near_grass;
};

// Up to three rays of a few centimetres: the triangle shown, the way past it (StartPast), the blade shown (ShowsGrass).
SunPixel SunPixelAt(int2 pixel, float4 position, bool near_grass) {
  const float3 toward_sun = sun[uint2(0, 0)].xyz;
  SunPixel result;
  result.position = position.xyz;
  result.normal = SurfaceNormal(pixel, position);
  result.offset = SurfaceOffset(position.w);
  result.sheet = NO_SHEET;
  result.exact = false;
  result.near_grass = near_grass;
  const bool edge_on = abs(dot(result.normal, toward_sun)) < EDGE_ON + (EDGE_ON_PER_METRE * position.w);
  const bool unselfed = (flags & SHEETS_UNSELFED) != 0u;
  if (edge_on || unselfed || ((flags & SHEETS_MET) != 0u && dot(result.normal, toward_sun) <= 0.f)) {
    const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
    RayDesc shown;
    shown.Origin = position.xyz + to_camera * (2.f * result.offset);
    shown.Direction = -to_camera;
    shown.TMin = 0.f;
    shown.TMax = 4.f * result.offset;
    TRACE_SURFACE(query, shown)
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
      const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
      if (edge_on) {
        result.exact = true;
        result.normal = HitNormal(record, query.CommittedPrimitiveIndex(), shown.Direction, query.CommittedObjectToWorld3x4());
      }
      if (((records[record].z >> 16) & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN) result.sheet = record;
    }
  }
  result.planar = Planar(pixel, position, result.normal);
  result.origin = StartPast(RayOrigin(position, result.normal, result.planar), position);
  const bool turned_to_sun = (unselfed && result.sheet != NO_SHEET) || dot(result.normal, toward_sun) > 0.f;
  result.sun_side = !turned_to_sun && (result.sheet != NO_SHEET || (near_grass && ShowsGrass(position)));
  result.turned_away = !turned_to_sun && !result.sun_side;
  return result;
}

// Where the pixel's ray toward `direction` starts, the exact and the solid one alike.
float3 SunStart(SunPixel pixel, float3 direction) {
  if (pixel.turned_away || (pixel.sun_side && pixel.sheet != NO_SHEET)) return pixel.position + (direction - (pixel.exact ? pixel.normal : 0.f)) * pixel.offset;
  if (pixel.sun_side) return pixel.position + direction * pixel.offset;
  return pixel.planar ? (pixel.origin + direction * pixel.offset) : pixel.origin;
}

// Whether a solid thing the ray met blocks the exact ray wholly. `record_flags`: the met record's.
bool SunBlocks(uint record_flags, float met, bool turned_away) {
  if (!turned_away && (flags & LEAF_LIGHT) != 0u) return (record_flags & (RECORD_MASKED | RECORD_THIN)) == 0u || (record_flags & RECORD_GRASS) != 0u;
  // Without Light Through Leaves only the pixel's own banner lets the sun through (SunRay's `sheet`). The memory does not
  // know which one that was, so near the start every banner counts as it.
  return turned_away || (flags & SHEETS_UNSELFED) == 0u || met >= SHEET_SELF_REACH || (record_flags & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) != RECORD_THIN;
}

// The solid ray: no only where the exact ray from the same start (SunStart) would be blocked wholly. `turned_away`: of the
// pixel the start belongs to. One gap, the exact ray's: SunRay goes on 1 cm past each cloth or swaying leaf, so it can pass a
// solid plate right behind one; this ray is blocked there, as the sun is (sun_seen_cs.hlsl counts those pixels apart).
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_VisibilityTest.hlsli, over
// RAB_GetConservativeVisibility: "if unsure, assume the light is visible"; its rays leave out see-through and cut-out things by
// instance mask. [OURS: the met record beside the mask] here swaying leaves and soldiers' cloth share an instance, so one mask,
// with solids (rt_d3d12.hpp, the units' instance).
// CONTROL_SUN_SOLID_ALL (tests): the torches' solid ray, cloth and leaves block. CONTROL_SUN_SOLID_MASK (tests): the leaves'
// instances left out, the records not asked. Both must fail A-8c.
bool SunSeenConservative(float3 origin, float3 direction, bool turned_away) {
#if defined(CONTROL_SUN_SOLID_ALL)
  const uint instances = NO_GRASS_SMOKE;
#else
  const uint instances = (!turned_away && (flags & LEAF_LIGHT) != 0u) ? (NO_GRASS_SMOKE & NO_LEAVES) : NO_GRASS_SMOKE;
#endif
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
  {
    SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) solid;
    solid.TraceRayInline(scene, RAY_FLAG_NONE, instances, ray);
    solid.Proceed();
    if (solid.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return true;
#if defined(CONTROL_SUN_SOLID_ALL) || defined(CONTROL_SUN_SOLID_MASK)
    return false;
#else
    if (SunBlocks(records[solid.CommittedInstanceID() + solid.CommittedGeometryIndex()].z >> 16, solid.CommittedRayT(), turned_away)) return false;
#endif
  }
  // A thing that lets light through was met first: the nearest one each time, as SunRay steps.
  [loop]
  for (uint layer = 0u; layer < THIN_HITS; ++layer) {
    SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) nearest;
    nearest.TraceRayInline(scene, RAY_FLAG_NONE, instances, ray);
    nearest.Proceed();
    if (nearest.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return true;
    const float met = nearest.CommittedRayT();
    if (SunBlocks(records[nearest.CommittedInstanceID() + nearest.CommittedGeometryIndex()].z >> 16, met, turned_away)) return false;
    if (met + 0.01f >= ray.TMax) return true;
    ray.TMin = met + 0.01f;
  }
  return true;
}

// The exact ray of one point of the disk: V (leaves, cloth, grass, smoke) and, with Coloured Shadows, `colour`, the colour the
// light took on its way (1: none). `smoke`: the smoke's part of V.
float SunSeen(SunPixel pixel, float3 direction, out float3 colour, out float smoke) {
  colour = 1.f;
  smoke = 1.f;
  const float3 start = SunStart(pixel, direction);
  if (pixel.turned_away) return OccludedSolid(start, direction, 1.0e4f) ? 0.f : 1.f;
  sun_tint = 1.f;
  float seen = SunRay(start, direction, NO_GRASS_SMOKE, ((flags & SHEETS_UNSELFED) != 0u) ? pixel.sheet : NO_SHEET).x;
  colour = sun_tint;
  if (seen > 0.f && pixel.near_grass) {
    RayDesc ray;
    ray.Origin = start;
    ray.Direction = direction;
    ray.TMin = min(GRASS_SELF_SURFACE_OFFSETS * pixel.offset, GRASS_SELF_REACH);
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
