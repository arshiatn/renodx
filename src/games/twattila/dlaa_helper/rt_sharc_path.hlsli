/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The paths that read SHaRC Radiance Cache (rt_path.hlsli's PathRadiance in SHaRC's builds; rt_sharc.hlsli: compiled with
// NVIDIA's SHaRC 1.8.3 headers, not part of this file), RTX Remix's order [NV: dxvk-remix a437ee8c src\dxvk\shaders\rtx:
// RXu = pass\sharc\sharc_integrator_utilities.slangh, RXi = algorithm\integrator_indirect.slangh] with its read gate, and
// RTXPT's by a number [NV: RTXPT 303b408 Rtxpt\Shaders\PathTracer].
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_PATH_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_PATH_HLSLI_

// What the read gates know of a path.
struct PathCone {
  float width;      // metres, at the ray's start
  float angle;      // the whole cone's, radians
  float roughness;  // the sum over the surfaces it scattered at [NV: RXu:317-326]
};
static PathCone path_start;  // of the ray PathRadiance is asked for: its caller's (ScreenCone)

// The cone after a scatter with `density` a unit of solid angle (a mirror's: 1e30) at a surface of `roughness` (its lobe's
// alpha is the square) [NV: RTXPT PathTracerHelpers.hlsli:181-184, PathTracerHandleHit.hlsli:116].
PathCone ScatteredCone(PathCone cone, float density, float roughness) {
  cone.angle = min(cone.angle + 0.6f * acos(max(-1.f, 1.f - 1.f / (6.2831853f * density))), 6.2831853f);
  cone.roughness += roughness;
  return cone;
}

// The cone of a ray leaving a surface the camera sees `depth` metres away: a pixel's [NV: RTXPT PathTracerShared.h:138],
// after that scatter.
PathCone ScreenCone(float depth, float density, float roughness) {
  PathCone cone;
  cone.angle = atan(2.f / (length(view_projection[1].xyz) * height));
  cone.width = depth * cone.angle;
  cone.roughness = 0.f;
  return ScatteredCone(cone, density, roughness);
}

// The light a voxel at a path's hit knows (false: none), `ray_length` the ray's, `cone` the path's there. The ray is longer
// than the voxel's diagonal, and its footprint by the roughnesses met wider than a voxel [NV: RXu:251-262]; with sharc_cone_voxels
// over 0 the cone wider than that many voxels instead [NV: RTXPT PathTracerSHaRC.hlsli:274-279, Rtxpt\Sharc\SharcIntegration.h:60].
// A hit's glow is not the voxel's: 0 [NV: RXu:232].
bool CacheRead(float3 position, float3 normal, float ray_length, PathCone cone, float3 demodulation, out float3 light_there) {
  light_there = 0.f;
  const float voxel = SharcVoxelSize(position);
  float reach = cone.width / max(sharc_cone_voxels, 1e-6f);
  if (sharc_cone_voxels <= 0.f) {
    const float roughness = min(cone.roughness, 0.99f);
    const float alpha = roughness * roughness;
    reach = ray_length * sqrt(0.5f * alpha * alpha / (1.f - alpha * alpha));
  }
  if (ray_length <= voxel * 1.7320508f || reach <= voxel) return false;
  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, normal, 0.f, demodulation), light_there, false);
}

// The light arriving along a ray (its first surface's distance, 1e30: none, and normal; `sky_calibration`: SkyCalibration's,
// for the sky it meets first; `path`: its path id, rt_scene.hlsli DIM_*; `bounce`: the Light Bounce's, not a reflection). At a hit the
// cache is asked first [NV: RXi:449-457]; it knows the light that came by later bounces, so the hit's own (the sun's and the
// torches') is made fresh beside it, and the path ends [NV: RXi:938-951]. No voxel answers: the hit's own light, and on. After the
// last lit hit one more ray, whose hit counts where a voxel answers [NV: RTXPT PathTracerHandleHit.hlsli:361-376, :396-414].
// Rays after the first end nowhere, whatever the player's Light Bounce range [NV: RTXPT kMaxRayTravel; Remix's tMax].
float3 PathRadiance(float3 origin, float3 direction, float range, float3 sky_calibration, uint2 seed, uint path, bool bounce,
                    SHORT_GO_ON(bool short_go_on) out float first_distance, out float3 first_normal) {
  first_distance = 1e30f;
  first_normal = 0.f;
  float3 radiance = 0.f;
  float3 throughput = 1.f;
  float3 leaving_normal = 0.f;
  PathCone cone = path_start;
#if defined(PATH_ROULETTE)
  // As in the paths without SHaRC (rt_path.hlsli): an ended path still takes its next ray's sky and cached light, the boost is for
  // a path that lives on, from its next hit's own light [NV: RTXPT PathTracerHandleHit.hlsli:361-376, :409-418, :487-493].
  float roulette_boost = 1.f;
  bool roulette_ended = false;
#if !defined(GI_RTXDI)
  if (roulette_runs) roulette_ended = RouletteEnds(roulette_colour, 1u, seed, path, roulette_boost);
#endif
#endif
  [loop]
  for (uint vertex = 0u; vertex <= PATH_BOUNCES + 1u; ++vertex) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
#if defined(NRD_HIT_CLAMP)
    ray.TMax = (vertex == 0u) ? max(range, nrd_reach) : SHARC_RAY_LENGTH;
    TRACE_SURFACE(query, ray)
    const bool met = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (vertex == 0u) nrd_first_hit = met ? query.CommittedRayT() : 1e30f;
    const bool hit = met && (vertex != 0u || query.CommittedRayT() <= range);
#else
    ray.TMax = (vertex == 0u) ? range : SHARC_RAY_LENGTH;
    TRACE_SURFACE(query, ray)
    const bool hit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
#endif
    if (!hit) {
      float3 sky;
      if (EscapedSky(throughput, vertex, origin, direction, range, sky_calibration, leaving_normal, KeptShade(), sky)) radiance += sky;
      break;
    }
    const float ray_length = query.CommittedRayT();
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const SurfacePoint surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                                       query.CommittedObjectToWorld3x4(), direction);
    const float3 position = surface_point.position;
    const float3 normal = surface_point.face_normal;
    cone.width += cone.angle * ray_length;
    if (vertex == 0u) {
      first_distance = ray_length;
#if defined(GI_RTXDI)
      first_position = position;
#endif
      if (bounce) first_normal = normal;
    }
#if defined(GI_RTXDI)
    const bool relit = false;
#else
    const bool relit = bounce && (path_flags & PATH_REUSE) != 0u;  // the older reuse: Validate reads HitLight's again
#endif
    // [OURS until R-2386: a reflection's first hit takes the screen's whole light where the screen shows it: of a hit's material
    // the base colour alone is known, and metal and fire would go dark in every mirror. NVIDIA lights the hit's own.]
    float3 light_there;
    if ((relit || (!bounce && vertex == 0u) || (sharc_flags & SHARC_SCREEN_FIRST) != 0u) && HitLight(position, GlobalPlace(position), normal, light_there)) {
      radiance += throughput * light_there;
      break;
    }
    if (vertex == 0u) first_normal = normal;
    const float3 colour = HitColour(position, normal);
    const bool known = CacheRead(position, normal, ray_length, cone, SharcDemodulation(colour), light_there);
    if (known) radiance += throughput * light_there;
    if (vertex > PATH_BOUNCES && !known) break;
    if (known && (sharc_flags & SHARC_WHOLE_LIGHT) != 0u) break;
#if defined(PATH_ROULETTE)
    if (roulette_ended) break;
    throughput *= roulette_boost;
    roulette_boost = 1.f;
#endif
    const float transmittance = SurfaceTransmittance(records[record_index].z >> 16);
    radiance += throughput
                * UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), normal, colour,
                              transmittance, uint4(seed, frame, DIM_PATH_LIGHTS + path * 32u + vertex * 2u));
    if (known) break;
    throughput *= colour;
    // [OURS until R-2386: a leaf or cloth passes a fixed share of the paths, as in the update (rt_sharc_update.hlsli).]
    const bool through = transmittance > 0.f && Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)) < transmittance;
    leaving_normal = through ? -normal : normal;
    origin = LeavingOrigin(position, leaving_normal, surface_point.error_scale);
#if defined(NRD_SAMPLER_ARMS)
    const float2 next = PathDirectionPair(seed, path, vertex);
#else
    const float2 next = float2(Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                               Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
#endif
    direction = CosineDirection(leaving_normal, next.x, next.y);
#if defined(PATH_TEST_ROWS)
    // Sky Light at Path End: after the last lit hit the learned shade where the next ray would leave the range, in that ray's
    // place (rt_path.hlsli).
    if (vertex == PATH_BOUNCES && (lights_in_bounce & LIGHTS_TAIL_SKY) != 0u) {
      if (!SURFACE_OCCLUDED(origin, direction, FirstRange())) radiance += throughput * KeptShade();
      break;
    }
#endif
    cone = ScatteredCone(cone, max(dot(leaving_normal, direction), 0.f) / 3.14159265f * (through ? transmittance : (1.f - transmittance)), 1.f);
#if defined(PATH_ROULETTE)
    if (roulette_runs && vertex < PATH_BOUNCES) roulette_ended = RouletteEnds(roulette_colour * throughput, vertex + 2u, seed, path, roulette_boost);
#endif
  }
  return radiance;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_PATH_HLSLI_
