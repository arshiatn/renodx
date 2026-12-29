/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where a kept bounce point is now: it is a triangle of its body, and moves with it (R-2735). Falcor's default form, the ReSTIR PT
// paper's code: a hit is kept as instance, triangle and barycentrics, its place and its face's normal taken anew in today's scene
// (Falcor Source\Modules\ReSTIRPathTracing\PathReservoir.slang:254-297, Shift.slang:170-174, :288).
// The includer says what the table answers by: BODIES_SAME_SCENE (the scene is the one the numbers were written in) and
// BODIES_KNOWN (the table holds last frame's numbers); neither: every body is gone, and every one new.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_PLACE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_PLACE_HLSLI_

#include "./rt_body_map.h"
#include "./rt_scene.hlsli"

ByteAddressBuffer body_map : register(t36);            // rt_body_map.h
ByteAddressBuffer scene_instances[2] : register(t37);  // the TLAS's descs, their places from the map's origin

uint BodyPair(uint number) {
  return ((number & BODY_CLUSTER) != 0u) ? BODY_MAP_CLUSTERS + (number & ~BODY_CLUSTER) * BODY_PAIR_BYTES : BODY_MAP_PLACED + number * BODY_PAIR_BYTES;
}
// Last frame's body `last` in this scene, or this scene's `now` in last frame's; BODY_NONE: not there.
uint BodyNow(uint last) {
  if (BODIES_SAME_SCENE) return last;
  return BODIES_KNOWN ? body_map.Load(BodyPair(last)) : BODY_NONE;
}
uint BodyLast(uint now) {
  const uint last = body_map.Load(BodyPair(now) + 4u);
  if (last == BODY_STILL) return BODY_STILL;
  if (BODIES_SAME_SCENE) return now;
  return BODIES_KNOWN ? last : BODY_NONE;
}

// Which of `scene_instances` and which header word the scene a path asks has. Where nothing was built anew since the last trace, last
// frame's scene is this one (PtTemporalShift asks today's then), and the other set the one before it.
#if defined(PT_LAST_TABLES) && !defined(MUTANT_LAST_PLACE_TODAY)
#define BODY_ROWS(today) (pt_asks_last ? 1u - (today) : (today))
#else
#define BODY_ROWS(today) (today)  // MUTANT_LAST_PLACE_TODAY, tests only: today's rows for last frame's
#endif
#if defined(PT_LAST_TABLES)
#define BODY_FIRST_CLUSTER_WORD (pt_asks_last ? BODY_MAP_FIRST_CLUSTER_RECORD_LAST : BODY_MAP_FIRST_CLUSTER_RECORD)
#else
#define BODY_FIRST_CLUSTER_WORD BODY_MAP_FIRST_CLUSTER_RECORD
#endif

uint BodyBarycentrics(float2 barycentrics) {
  const uint2 quantized = uint2(round(saturate(barycentrics) * 65535.f));
#if defined(MUTANT_BODY_SWAPPED)
  return quantized.y | (quantized.x << 16);  // tests only
#endif
  return quantized.x | (quantized.y << 16);
}

float2 BodyPoint(uint barycentrics) { return float2(barycentrics & 0xFFFFu, barycentrics >> 16) / 65535.f; }  // of BodyBarycentrics

// The last BodyPlace's triangle, counted from its record's first.
static uint body_primitive = 0u;
#if defined(PT_POINT_VALUES)
static uint body_record;     // its record
static float3x3 body_rows;   // its instance's turn into the world
#endif

// The point `hit` {body, triangle, BodyBarycentrics} of this scene, or while pt_asks_last of last frame's: its place from the map's origin, its face's normal (`back`:
// turned against the corners' order, as the path met it), the triangle's area in the world, its record, with
// -D PT_BODY_POINTS=3 its `geometry`'s, and the error scale of its rays' starts (LeavingOrigin). False: no triangle there (a cluster's
// garbage triangle is out of the structure while its corners stand as they came, finite ones among them),
// or a soldier's cut took this point of it since: such a path is undefined in today's scene, its weight 0, its confidence kept [NV: Wyman et
// al. 2023, A Gentle Introduction to ReSTIR, side note 8 (a path's points glued to their triangles), 5.1.1 and Algorithm 4, lines 6 and 7;
// the test at the point is the rays' own, StandsAt: RTX Remix a437ee8 opaque_surface_material_blending.slangh:73-74].
// HitSurfacePoint's sums in its order (rt_scene.hlsli); precise: every pass gives the point the same bits.
#if PT_BODY_POINTS == 3
bool BodyPlace(uint3 hit, uint geometry, bool back, out float3 position, out float3 normal, out float area, out uint record, out float error_scale) {
#else
bool BodyPlace(uint3 hit, bool back, out float3 position, out float3 normal, out float area, out uint record) {
#endif
  // A compact cluster's corners lie at their places in the world.
  float3x4 to_world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  if ((hit.x & BODY_CLUSTER) != 0u) {
    record = body_map.Load(BODY_FIRST_CLUSTER_WORD) + (hit.x & ~BODY_CLUSTER);
  } else {
    // D3D12_RAYTRACING_INSTANCE_DESC: 48 bytes of rows, then the InstanceID's 24 bits.
    const uint set = BODY_ROWS(body_map.Load(BODY_MAP_PLACED_LAST) & 1u);
    const uint desc = hit.x * 64u;
    to_world = float3x4(asfloat(scene_instances[set].Load4(desc)), asfloat(scene_instances[set].Load4(desc + 16u)), asfloat(scene_instances[set].Load4(desc + 32u)));
    record = scene_instances[set].Load(desc + 48u) & 0xFFFFFFu;
  }
#if PT_BODY_POINTS == 3
  // `hit`'s triangle counts through the whole mesh, from its first geometry's; a corner is found by its geometry's own record.
  const uint primitive = hit.y + SCENE_RECORD(record).y - SCENE_RECORD(record + geometry).y;
  record += geometry;
#else
  const uint primitive = hit.y;
#endif
  float3 v0;
  float3 v1;
  float3 v2;
  TriangleCorners(record, primitive, v0, v1, v2);
  body_primitive = primitive;
#if defined(PT_POINT_VALUES)
  body_record = record;
  body_rows = (float3x3)to_world;
#endif
  const float2 barycentrics = BodyPoint(hit.z);
  precise const float3 object_position = v0 * (1.f - (barycentrics.x + barycentrics.y)) + v1 * barycentrics.x + v2 * barycentrics.y;
  precise const float3 place = mul(to_world, float4(object_position, 1.f));
  position = place;
#if PT_BODY_POINTS == 3
  const float3 extent = mul(abs((float3x3)to_world), max(abs(v0), max(abs(v1), abs(v2))));
#if defined(PT_LAST_SCENE_BUILD)
  const float3 seen = abs(EyePlace(place) - (pt_asks_last ? pt_last_step : 0.f));
#else
  const float3 seen = abs(EyePlace(place));
#endif
  error_scale = max(max(seen.x, max(seen.y, seen.z)), max(extent.x, max(extent.y, extent.z)));
#endif
#if defined(MUTANT_BODY_LAST_NORMAL)
  // tests only: the face as last frame's pose of the body has it.
  const uint last = BodyLast(hit.x);
  if ((hit.x & BODY_CLUSTER) == 0u && last < BODY_CLUSTER) {
    const uint set = 1u - (body_map.Load(BODY_MAP_PLACED_LAST) & 1u);
    const uint desc = last * 64u;
    to_world = float3x4(asfloat(scene_instances[set].Load4(desc)), asfloat(scene_instances[set].Load4(desc + 16u)), asfloat(scene_instances[set].Load4(desc + 32u)));
  }
#endif
  precise const float3 object_cross = cross(v1 - v0, v2 - v0);
  precise const float3 object_normal = object_cross * rsqrt(max(1.175494351e-38f, dot(object_cross, object_cross)));
  precise const float3 world_normal = WorldNormal(object_normal, to_world);
  precise const float3 flat_normal = world_normal * rsqrt(max(1.175494351e-38f, dot(world_normal, world_normal)));
  normal = back ? -flat_normal : flat_normal;
  precise const float3 world_cross = cross(mul((float3x3)to_world, v1 - v0), mul((float3x3)to_world, v2 - v0));
  precise const float world_area = 0.5f * length(world_cross);
  area = world_area;
  const uint4 held = SCENE_RECORD(record);
  // Any other left-out triangle's corners are no numbers.
  return !((hit.x & BODY_CLUSTER) != 0u && GarbageTriangle(v0, v1, v2, MAX_PART)) && area > 0.f && area < 1.0e30f
         && (!MayBeCut(held) || StandsAt(TriangleUvs(record, primitive), ((held.z >> 16) & RECORD_MASKED) != 0u, barycentrics));
}

#if PT_BODY_POINTS == 3
// Last frame's place of this scene's point `hit` (BodyPlace's words) less today's: the same corners' weights at both, for the ray's own place
// differs from the kept weights' by their rounding, and a wide standing triangle would seem to move. 0 where last frame's scene is not known, or did not
// have the triangle there [NV: RTXDI FullSample SceneGeometry.hlsli:89-98 takes today's vertices then], or a cut took the point [OURS: the
// same rule; no cut there].
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:229 (prevWorldSpacePosition - worldSpacePosition).
float3 BodyStep(uint3 hit, uint geometry) {
  if ((g_Const.flags & PT_LAST_SCENE) == 0u || BODIES_SAME_SCENE) return 0.f;
#if defined(MUTANT_PSR_BODY_TODAY)
  const uint last = (BodyLast(hit.x) >= BODY_STILL) ? BODY_STILL : hit.x;  // tests only: today's number asked of last frame's scene
#elif defined(MUTANT_PSR_NEW_STANDS)
  const uint last = (BodyLast(hit.x) == BODY_NONE) ? hit.x : BodyLast(hit.x);  // tests only: a new body taken for the one that had its number
#else
  const uint last = BodyLast(hit.x);
#endif
  if (last >= BODY_STILL) return 0.f;
  float3 place, last_place, normal;
  float area, error_scale;
  uint record;
  if (!BodyPlace(hit, geometry, false, place, normal, area, record, error_scale)) return 0.f;
  pt_asks_last = true;
  const bool stood = BodyPlace(uint3(last, hit.yz), geometry, false, last_place, normal, area, record, error_scale);
  pt_asks_last = false;
  return stood ? (last_place - place) : 0.f;
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_PLACE_HLSLI_
