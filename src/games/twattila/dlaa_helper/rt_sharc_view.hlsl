/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The pictures NVIDIA asks to look at before a light cache's numbers are trusted [NV: SHARC AGENTS.md:317, docs\Integration.md:179-196], as
// the bounce of one frame (rt_sharc.hlsli: compiled with NVIDIA's SHaRC 1.8.3 headers, not part of this file). The host runs it before the
// paths, whose light then takes its place there, and shows the picture at the frame's end (rt_d3d12.hpp sharc_view_).
// Alpha 0: the game's lighting adds none of it, and the Debug View knows the picture by it (rt_debug.cs_5_0.hlsl).
// Builds (build.ps1, SHARC_QUERY=1 PATH_ONE_SAMPLE): as rt_path_sharc_one's, with micromaps (_omm) and without.
// As the paths' (rt_path.cs_6_5.hlsl).
#define PATH_ROULETTE
#define SMOKE_READ
#define SMOKE_LIT
#define PATH_COUNTS_RAYS  // rt_sharc_path.hlsli path_rays
#include "./rt_path.hlsli"

// The Light Bounce's rays of one texel, as PathTraceTexel starts them: green one, red two or more, black none (the sky, or a direction under
// the drawn triangle) [NV: SHARC docs\Integration.md:179-190, "green = 1 indirect bounce, red = 2+ indirect bounces"].
float3 BounceHeat(uint2 id) {
  float3 normal;
  float3 origin;
  DrawnFace face;
  const float4 position = TexelSurface(id, normal, origin, face);
  if (position.w <= 0.f) return 0.f;
  const uint2 pixel = min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float sheet_share = SeenSheetShare(pixel);
  const bool through = sheet_share > 0.f && Random(uint4(id, frame, DIM_SEEN_SHEET)) < sheet_share;
  const float3 leaving_normal = through ? -normal : normal;
  const float side_share = through ? sheet_share : 1.f - sheet_share;
  const float3 direction = CosineDirection(leaving_normal, Random(uint4(id, frame, DIM_FIRST_DIRECTION)), Random(uint4(id, frame, DIM_FIRST_DIRECTION + 1u)));
  if (UnderFace(FaceToward(face, normal, direction, sheet_share), direction)) return 0.f;
  path_start = ScreenCone(position.w, side_share * dot(leaving_normal, direction) / 3.14159265f, 1.f, side_share);
  roulette_runs = (path_flags & PATH_REUSE) == 0u && (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;
  roulette_colour = ((path_flags & PATH_GUIDES) != 0u) ? guide_albedo[pixel].rgb : UNSEEN_ALBEDO;
  float first_distance;
  float3 first_normal;
  PathRadiance(RayStart(through ? StartBehind(position, face, normal, view_projection[1], view_projection[3]) : origin, face, direction), direction, FirstRange(),
               RayBegin(face, PATH_RAY_TMIN), SkyCalibration(leaving_normal), id, 0u, true, SHORT_GO_ON(true) first_distance, first_normal);
  return (path_rays > 1u) ? float3(1.f, 0.f, 0.f) : float3(0.f, 1.f, 0.f);
}

// The cache at the surface the camera sees [NV: RTXPT 1.9.0 PathTracerSHaRC.hlsli:305-345], by the triangle the camera's own ray meets: a cell's
// key has that triangle's normal, not the picture's.
float3 CellSeen(uint2 id, uint view) {
  const float4 seen = positions[min(id * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)];
  if (seen.w <= 0.f) return 0.f;
  RayDesc ray;
  ray.Origin = Camera();
  ray.Direction = normalize(seen.xyz - ray.Origin);
  ray.TMin = 0.f;
  ray.TMax = SHARC_RAY_LENGTH;
  start_card = NO_CARD;
  TRACE_SURFACE(query, ray)
  if (query.CommittedStatus() == COMMITTED_NOTHING) return 0.f;
  const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
  const SurfacePoint surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                                     query.CommittedObjectToWorld3x4(), ray.Direction, HIT_CARD(query));
  const SharcParameters sharc = Sharc();
  // Demodulation 1: the light as the cell holds it.
  const SharcHitData hit = MakeSharcHit(surface_point.position, surface_point.face_normal, records[record_index].z >> 16, 0.f, 1.f);
  if (view == SHARC_VIEW_CELLS) return HashGridDebugColoredHash(hit.positionWorld, hit.normalWorld, sharc.hashGridParameters);
  if (view == SHARC_VIEW_SEARCHES) return HashGridDebugHashCollisions(hit.positionWorld, hit.normalWorld, sharc.hashGridParameters, sharc.hashGridData);
  float3 light;
  return SharcGetCachedRadiance(sharc, hit, light, false) ? (light / (1.f + light)) : 0.f;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  fade_pixel = id.xy;
#if defined(UNSEEN_IN_GROUP)
  group_slot = index;
#endif
  const uint view = (sharc_flags >> SHARC_VIEW_SHIFT) & 7u;
  float3 picture;
  if (view == SHARC_VIEW_HEAT) {
    picture = BounceHeat(id.xy);
  } else if (view == SHARC_VIEW_PLACES) {
    picture = HashGridDebugOccupancy(id.xy, uint2(bounce_width, bounce_height), Sharc().hashGridData);
  } else {
    picture = CellSeen(id.xy, view);
  }
  bounce[id.xy] = float4(picture, 0.f);
}
