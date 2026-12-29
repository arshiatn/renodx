/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Tests only (recorder builds under RENODX_TW_TEST_FACE_FROM_SCENE, rt_d3d12.hpp; no player ever sets it): the drawn triangles' normals (geo_normals) of a
// recording from before the draws gave them, out of the scene. A pixel takes the triangle its camera ray meets at the place it shows (rt_reference.hlsli RefPrimary's
// ray, window and limit), its three corners each on the raster's grid of 1 / 256 pixel at their own depth [D3D11.3 functional specification: the rasterizer's
// 16.8 fixed point], as a draw's derivatives of the place see it; packed as rt_positions.cs_5_0.hlsl hands a drawn one on. 0 where nothing lies there: a
// blade, a body the scene has not.
// Build (build.ps1, recorder builds): dxc -T cs_6_5 -Fh rt_face_fill.h -Vn RT_FACE_FILL; its twin for a scene with micromaps: cs_6_9, OPACITY_MICROMAPS, RT_FACE_FILL_OMM.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"

RWTexture2D<uint> filled_normals : register(u113);

static const float OFF_PIXEL = 1e-3f;  // rt_reference.hlsli REF_OFF_PIXEL

// `corner` where the raster has it: its pixel rounded to 1 / 256, its view depth kept. (The jitter's part of the grid is left out: a corner moves by at most half a step
// either way.)
float3 OnRasterGrid(float3 corner) {
  const float4 clip = ClipOf(corner, view_projection);
  if (!(clip.w > 1e-3f)) return corner;
  const float2 pixels = clip.xy / clip.w * float2(0.5f * width, -0.5f * height);
  const float2 moved = (round(pixels * 256.f) / 256.f - pixels) * float2(2.f / width, -2.f / height) * clip.w;
  const float3 up_by_depth = cross(view_projection[1].xyz, view_projection[3].xyz);
  return corner + (up_by_depth * moved.x + cross(view_projection[3].xyz, view_projection[0].xyz) * moved.y) / dot(view_projection[0].xyz, up_by_depth);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  SceneRayFlags();
  if (id.x >= width || id.y >= height) return;
  filled_normals[id.xy] = 0u;
  const float4 position = positions[id.xy];
  if (!(position.w > 0.f)) return;
  const float3 camera = sun[uint2(1, 0)].xyz;  // rt_path.hlsli Camera
  const float3 to_surface = position.xyz - camera;
  const float4 start_place = TracedGroundPlace(position, camera);
  const float distance_to = (start_place.w < 0.f) ? distance(start_place.xyz, camera) : length(to_surface);
  const float window = max(0.5f, distance_to * distance_to * (8.f / 16777216.f));
  const float before = min(distance_to, window);
  RayDesc ray;
  ray.Direction = to_surface / max(length(to_surface), 1e-6f);
  ray.Origin = camera + ray.Direction * (distance_to - before);
  ray.TMin = 0.f;
  ray.TMax = before + window;
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, SOLID_THINGS & ~CARDS, ray);
  while (query.Proceed()) {
    if (CANDIDATE_PASSES(query)) query.CommitNonOpaqueTriangleHit();
  }
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT || abs(query.CommittedRayT() - before) > OFF_PIXEL * distance_to) return;
  const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
  const float3x4 object_to_world = query.CommittedObjectToWorld3x4();
  float3 v0;
  float3 v1;
  float3 v2;
  TriangleCorners(record_index, query.CommittedPrimitiveIndex(), v0, v1, v2);
  v0 = OnRasterGrid(mul(object_to_world, float4(v0, 1.f)));
  v1 = OnRasterGrid(mul(object_to_world, float4(v1, 1.f)));
  v2 = OnRasterGrid(mul(object_to_world, float4(v2, 1.f)));
  float3 normal = cross(v1 - v0, v2 - v0);
  const float size = abs(normal.x) + abs(normal.y) + abs(normal.z);
  if (!(size > 0.f)) return;  // no triangle left on the grid
  normal *= ((dot(normal, ray.Direction) > 0.f) ? -1.f : 1.f) / size;
  // [NV: Donut (MIT) include/donut/shaders/utils.hlsli:80-119, 0 to 65534 a part], then rt_positions.cs_5_0.hlsl's bit for a plant.
  float2 folded = normal.xy;
  if (normal.z < 0.f) folded = (1.f - abs(normal.yx)) * select(normal.xy >= 0.f, 1.f, -1.f);
  const uint2 parts = uint2(round(saturate(folded * 0.5f + 0.5f) * 65534.f));
  const bool plant = ((records[record_index].z >> 16) & RECORD_MASKED) != 0u;
  filled_normals[id.xy] = parts.x | ((plant ? (min(parts.y, 0xFFFDu) | 1u) : max(parts.y & ~1u, (parts.x == 0u) ? 2u : 0u)) << 16);
}
