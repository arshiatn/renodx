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

uint BodyBarycentrics(float2 barycentrics) {
  const uint2 quantized = uint2(round(saturate(barycentrics) * 65535.f));
#if defined(MUTANT_BODY_SWAPPED)
  return quantized.y | (quantized.x << 16);  // tests only
#endif
  return quantized.x | (quantized.y << 16);
}

// The point `hit` {body, triangle, BodyBarycentrics} of this scene: its place from the map's origin, its face's normal (`back`:
// turned against the corners' order, as the path met it), the triangle's area in the world and its record. False: no triangle there,
// or a soldier's cut took this point of it since: such a path is undefined in today's scene, its weight 0, its confidence kept [NV: Wyman et
// al. 2023, A Gentle Introduction to ReSTIR, side note 8 (a path's points glued to their triangles), 5.1.1 and Algorithm 4, lines 6 and 7;
// the test at the point is the rays' own, StandsAt: RTX Remix a437ee8 opaque_surface_material_blending.slangh:73-74].
// HitSurfacePoint's sums in its order (rt_scene.hlsli); precise: every pass gives the point the same bits.
bool BodyPlace(uint3 hit, bool back, out float3 position, out float3 normal, out float area, out uint record) {
  // A compact cluster's corners lie at their places in the world.
  float3x4 to_world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  if ((hit.x & BODY_CLUSTER) != 0u) {
    record = body_map.Load(BODY_MAP_FIRST_CLUSTER_RECORD) + (hit.x & ~BODY_CLUSTER);
  } else {
    // D3D12_RAYTRACING_INSTANCE_DESC: 48 bytes of rows, then the InstanceID's 24 bits.
    const uint set = body_map.Load(BODY_MAP_PLACED_LAST) & 1u;
    const uint desc = hit.x * 64u;
    to_world = float3x4(asfloat(scene_instances[set].Load4(desc)), asfloat(scene_instances[set].Load4(desc + 16u)), asfloat(scene_instances[set].Load4(desc + 32u)));
    record = scene_instances[set].Load(desc + 48u) & 0xFFFFFFu;
  }
  float3 v0;
  float3 v1;
  float3 v2;
  TriangleCorners(record, hit.y, v0, v1, v2);
  const float2 barycentrics = float2(hit.z & 0xFFFFu, hit.z >> 16) / 65535.f;
  precise const float3 object_position = v0 * (1.f - (barycentrics.x + barycentrics.y)) + v1 * barycentrics.x + v2 * barycentrics.y;
  precise const float3 place = mul(to_world, float4(object_position, 1.f));
  position = place;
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
  return area > 0.f && area < 1.0e30f && StandsAt(records[record], record, hit.y, barycentrics);  // left-out triangles' corners are no numbers
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_PLACE_HLSLI_
