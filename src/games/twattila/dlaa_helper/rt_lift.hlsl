/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smooth Shadow Edges (R-2638): how far the round surface a pixel's flat triangle is painted as stands over it (rt_scene.hlsli TerminatorLift), once a
// trace before its rays toward the sun and the torches read it (rt_camera.hlsli LiftOf). 0: a pixel without a drawn normal, a plant, what is captured
// as drawn, and what has no corners of the game's own (rt_hit_materials.hlsli).
// Test builds alone find the pixel's triangle (TEST_LIFT_BY_RAY, one short ray across the drawn place), until the draws name it themselves.
// Build (build.ps1, recorder builds): dxc -T cs_6_5 -D TEST_LIFT_BY_RAY; it runs with SMOOTH_EDGES_BUILD alone (rt_scene.hlsli smooth_edges).
// A plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl here.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

// What rt_material.hlsli reads textures and constants with: none for the corners.
#define MATERIAL_INPUTS LiftInputs
struct LiftInputs {
  float4 Sample(uint map, float3 place, float unit_level) { return 0.f; }
  float4 BlendScale(uint index) { return 0.f; }
  float4 BlendConstant(uint index) { return 0.f; }
  float ShroudSight(float2 uv) { return 1.f; }
};
#include "./rt_material.hlsli"
#include "./rt_hit_materials.hlsli"

StructuredBuffer<HitSurface> hit_surfaces : register(t2, space5);
RWTexture2DArray<float4> terminator_lift_written : register(u185);

// The triangle the ray met is the drawn one within this of its normal; else a decal or the ground in front of it.
static const float SAME_FACE = 0.99984770f;  // cos 1 degree

float3 PixelLift(uint2 pixel, float4 position, DrawnFace face) {
#if defined(TEST_LIFT_BY_RAY)
  const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
  const float offset = SurfaceOffset(position.w);
  RayDesc shown;
  shown.Origin = position.xyz + to_camera * (2.f * offset);
  shown.Direction = -to_camera;
  shown.TMin = 0.f;
  shown.TMax = 4.f * offset;
  TRACE_NEAREST(query, shown, NO_GRASS_SMOKE & ~LEAVES & ~CARDS)
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 0.f;  // a flat soldier's box is none: his number names no record
  const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
  if (((records[record].z >> 16) & (RECORD_THIN | RECORD_ENTRY)) != 0u) return 0.f;  // RECORD_ENTRY: its entry is not at its place in the TLAS
  const uint at = hit_frame[0].entries_first + query.CommittedInstanceIndex();
  const HitEntry entry = hit_entries[at];
  if (entry.surface == 0u) return 0.f;
  uint layout;
  if (entry.surface == HIT_SURFACE_BESIDE) {
    layout = hit_own_surfaces[at].layout;
  } else {
    layout = hit_surfaces[entry.surface].layout;
  }
  if (layout >= HIT_LAYOUTS) return 0.f;
  const uint kind = HIT_LAYOUT_KINDS[layout];  // the mesh's: a rock or a floor lies on one of these too
  if (kind != MATERIAL_KIND_RIGID && kind != MATERIAL_KIND_BLEND) return 0.f;
  const float3x4 object_to_world = query.CommittedObjectToWorld3x4();
  float3 corners[3];
  TriangleCorners(record, query.CommittedPrimitiveIndex(), corners[0], corners[1], corners[2]);
  uint corner;
  [unroll]
  for (corner = 0u; corner < 3u; ++corner) corners[corner] = mul(object_to_world, float4(corners[corner], 1.f));
  const float3 flat_normal = normalize(cross(corners[1] - corners[0], corners[2] - corners[0]));
  if (!(abs(dot(flat_normal, face.normal)) >= SAME_FACE)) return 0.f;
  const HitCorners painted = hit_corners[records[record].y + query.CommittedPrimitiveIndex()];
  MaterialWords words;
  HIT_CORNER_WORDS(words, corner, painted, entry, (float3x3)object_to_world)
  float3 normals[3];
  [unroll]
  for (corner = 0u; corner < 3u; ++corner) {
    float3 vectors[3];
    MaterialVectors(kind, words.low[corner], words.high[corner], words, vectors);
    normals[corner] = vectors[0];
  }
  const float2 barycentrics = query.CommittedTriangleBarycentrics();
  return TerminatorLift(corners, normals, float3(1.f - barycentrics.x - barycentrics.y, barycentrics), face.normal);
#else
  return 0.f;
#endif
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  SceneRayFlags();
  const bool traced_now = hit_frame[0].entries_first != HIT_NO_ENTRIES;
  const float4 position = positions[id.xy];
  float3 lift = 0.f;
  [branch] if (traced_now && position.w > 0.f) {
    const DrawnFace face = DrawnFaceAt(int2(id.xy), StartPlace(position));
    if (any(face.normal != 0.f) && !face.plant) lift = PixelLift(id.xy, position, face);
#if defined(TEST_LIFT_PLANTED)
    // Tests only, with the row at SMOOTH_EDGES_NVIDIA (the rule takes no lift where the flat side is lit): 25 cm off every solid, so that a
    // recording without corners shows whether the texture reaches the rays. Must change the picture.
    if (any(face.normal != 0.f) && !face.plant) lift = 0.25f * face.normal;
#endif
  }
  terminator_lift_written[uint3(id.xy, LiftSlice(false))] = float4(lift, 0.f);
  if ((smooth_edges & SMOOTH_EDGES_KEPT) != 0u && ((smooth_edges & SMOOTH_EDGES_FRESH) != 0u || !traced_now)) {
    terminator_lift_written[uint3(id.xy, LiftSlice(true))] = 0.f;
  }
}
