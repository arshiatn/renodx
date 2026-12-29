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

// The light a voxel at a path's hit knows (false: none), `record_flags` the hit's, `ray_length` the ray's, `cone` the path's there (rt_path.hlsli CellAnswers).
// A hit's glow is not the voxel's: 0 [NV: RXu:232].
bool CacheRead(float3 position, float3 normal, uint record_flags, float ray_length, PathCone cone, float3 demodulation, out float3 light_there) {
  light_there = 0.f;
  const float voxel = SharcVoxelSize(position);
  if (!CellAnswers(ray_length, cone, voxel)) return false;
  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, normal, record_flags, 0.f, demodulation), light_there, false);
}

#if defined(PATH_COUNTS_RAYS)
static uint path_rays = 0u;  // the rays PathRadiance sent (rt_sharc_view.hlsl)
#endif

// The light arriving along a ray (its first surface's distance, 1e30: none, and normal; `first_t_min`: where it begins (RayBegin); `sky_calibration`: SkyCalibration's,
// for the sky it meets first; `path`: its path id, rt_scene.hlsli DIM_*; `bounce`: the Light Bounce's, not a reflection). At a hit the
// cache is asked first [NV: RXi:449-457]; it knows the light that came by later bounces, so the hit's own (the sun's and the
// torches') is made fresh beside it, and the path ends [NV: RXi:938-951]. No voxel answers: the hit's own light, and on. After the
// last lit hit one more ray, whose hit counts where a voxel answers [NV: RTXPT PathTracerHandleHit.hlsli:361-376, :396-414].
// Rays after the first end nowhere, whatever the player's Light Bounce range [NV: RTXPT kMaxRayTravel; Remix's tMax].
float3 PathRadiance(float3 origin, float3 direction, float range, float first_t_min, float3 sky_calibration, uint2 seed, uint path, bool bounce,
                    SHORT_GO_ON(bool short_go_on) out float first_distance, out float3 first_normal) {
  first_distance = 1e30f;
  first_normal = 0.f;
  const uint card_before = start_card;  // the first ray leaves the caller's surface; each hit's rays their own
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
    SER_BEGIN
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = (vertex == 0u) ? first_t_min : 0.f;
#if defined(NRD_HIT_CLAMP)
    ray.TMax = (vertex == 0u) ? max(range, nrd_reach) : SHARC_RAY_LENGTH;
    TRACE_PATH_SURFACE(query, ray, met_water, vertex == 0u, range, SHARC_RAY_LENGTH, vertex > 0u, Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u + 1u)))
    const bool met = query.CommittedStatus() != COMMITTED_NOTHING;
#if defined(RT_HIT_MATERIALS)
    if (vertex == 0u) nrd_first_hit = met_water.behind ? met_water.length : (met ? query.CommittedRayT() : 1e30f);
#else
    if (vertex == 0u) nrd_first_hit = met ? query.CommittedRayT() : 1e30f;
#endif
    const bool hit = met && (vertex != 0u || MET_WATER(met_water) || query.CommittedRayT() <= range);
#else
    ray.TMax = (vertex == 0u) ? range : SHARC_RAY_LENGTH;
    TRACE_PATH_SURFACE(query, ray, met_water, vertex == 0u, range, SHARC_RAY_LENGTH, vertex > 0u, Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u + 1u)))
    const bool hit = query.CommittedStatus() != COMMITTED_NOTHING;
#endif
#if defined(PATH_COUNTS_RAYS)
    ++path_rays;
#endif
#if defined(HITS_SHINE)
    ShineReaches(vertex, hit ? query.CommittedRayT() : SKY_HIT_DISTANCE);
#endif
#if defined(RT_HIT_MATERIALS)
    // The path's first surface is the water then, as for every reader of the first hit: the light that goes from it toward the ray's start, whatever sends it
    // [NV: RTXDI fdbd9b3 FullSample BrdfRayTracing.hlsl:146-186, the secondary surface of ReSTIR GI, mirrors among them].
    if (vertex == 0u && met_water.behind) {
      first_distance = met_water.length;
      first_normal = met_water.normal;
#if defined(GI_RTXDI)
      first_position = met_water.position;
#endif
    }
#endif
    if (!hit) {
      SER_CHECK(0u)
#if defined(PATH_FIREFLY)
      path_place.cone = cone;
#endif
#if defined(RT_HIT_MATERIALS)
      if (met_water.behind) {
        radiance += throughput * SkyBehindWater(met_water, vertex, origin, direction, ray.TMax, sky_calibration, leaving_normal, KeptShade(), cone);
        break;
      }
#endif
      float3 sky;
      if (EscapedSky(throughput, vertex, origin, direction, range, first_t_min, sky_calibration, leaving_normal, KeptShade(), sky)) radiance += sky * WATER_LEFT(vertex == 0u, origin, direction, ray.TMax);
      break;
    }
#if defined(BOUNCE_CAMERA_RANGE)
    if (past_bounce_range) {
      SER_CHECK(0u)
      first_distance = query.CommittedRayT();
      break;
    }
#endif
    PATH_SORT(PATH_ENDS_HERE)
    const float ray_length = query.CommittedRayT();
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const SurfacePoint surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                                       query.CommittedObjectToWorld3x4(), direction, HIT_CARD(query));
    start_card = HIT_CARD(query);
    const float3 position = surface_point.position;
    const float3 normal = surface_point.face_normal;
    ConeReaches(ray_length, cone);
#if defined(PATH_FIREFLY)
    path_place.cone = cone;
    path_place.throughput = throughput;
#endif
    const float3 water_left = PART_WATER_LEFT(met_water, vertex == 0u, origin, direction, ray_length);
    if (vertex == 0u && !MET_WATER(met_water)) {
      first_distance = ray_length;
#if defined(GI_RTXDI)
      first_position = position;
#endif
      if (KeepsHitNormal(bounce)) first_normal = normal;
    } else {
      // The haze on this part, as in the paths without SHaRC (rt_path.hlsli) [NV: dx12_forest_ray_tracing
      // raytrace_beauty_gi.rgen.hlsl:1191-1206]. A cell's light is clear up to its reader, so before CacheRead [NV: dxvk-remix
      // integrator_indirect.slangh:449-457].
      const FogOnWay fog = FogBetween(origin, position, false);
      radiance += throughput * fog.light * ((direction.y > 0.f) ? water_left : 1.f);
      throughput *= fog.left;
    }
    throughput *= water_left;
#if defined(PATH_NEEAT)
    path_place.throughput = throughput;  // the votes' weight has the haze and the water in it
#endif
    // [OURS until R-2386: a reflection's first hit takes the screen's whole light where the screen shows it: of a hit's material
    // the base colour alone is known, and metal and fire would go dark in every mirror. NVIDIA lights the hit's own.]
    float3 light_there;
    if (((!bounce && vertex == 0u) || (sharc_flags & SHARC_SCREEN_FIRST) != 0u) && HitLight(position, GlobalPlace(position), normal, light_there)) {
      radiance += throughput * light_there;
      break;
    }
    if (vertex == 0u && !MET_WATER(met_water)) first_normal = normal;
#if defined(RT_HIT_MATERIALS)
    const HitMaterial material = READ_HIT_MATERIAL(query, surface_point, direction, cone);
    const MaterialSlot slot = SlotOf(material, COMMITTED_FLAGS(query), -direction);
#if defined(HITS_SHINE)
    ShineMeets(vertex, slot);
#endif
    const float3 colour = material.surface.base_colour;
#else
    const float3 colour = HitColour(position, normal);
#endif
    const bool known = CacheRead(position, normal, records[record_index].z >> 16, ray_length, cone, SharcDemodulation(colour), light_there);
    if (known) radiance += throughput * light_there;
    if (vertex > PATH_BOUNCES && !known) {
      SER_CHECK(2u)
      break;
    }
    if (known && (sharc_flags & SHARC_WHOLE_LIGHT) != 0u) break;
#if defined(PATH_ROULETTE)
    if (roulette_ended) {
      SER_CHECK(2u)
      break;
    }
    throughput *= roulette_boost;
    roulette_boost = 1.f;
#if defined(PATH_NEEAT)
    path_place.throughput = throughput;
#endif
#endif
#if defined(RT_HIT_MATERIALS)
    radiance += throughput
                * UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), slot, -direction,
                              uint4(seed, frame, DIM_PATH_LIGHTS + path * 32u + vertex * 2u));
    if (known) break;
#else
    const float transmittance = SurfaceTransmittance(COMMITTED_FLAGS(query));
    radiance += throughput
                * UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), SHADING_NORMAL(normal), colour,
                              transmittance, uint4(seed, frame, DIM_PATH_LIGHTS + path * 32u + vertex * 2u));
    if (known) break;
    throughput *= colour;
    // [OURS until R-2386: a leaf or cloth passes a fixed share of the paths, as in the update (rt_sharc_update.hlsli).]
    const bool through = transmittance > 0.f && Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)) < transmittance;
    leaving_normal = through ? -SHADING_NORMAL(normal) : SHADING_NORMAL(normal);
    origin = LeavingOrigin(position, through ? -normal : normal, surface_point.error_scale);
#endif
#if defined(NRD_SAMPLER_ARMS)
    const float2 next = PathDirectionPair(seed, path, vertex);
#else
    const float2 next = float2(Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u)),
                               Random(uint4(seed, frame, DIM_PATH_DIRECTION + path * 32u + vertex * 2u + 1u)));
#endif
#if defined(RT_HIT_MATERIALS)
    float3 next_direction;
    float next_density;
    float side_share;
    bool mirrored;
    const float3 kept = SlotDraw(slot, -direction, float3(Random(uint4(seed, frame, DIM_PATH_THROUGH + path * 32u + vertex * 2u)), next), next_direction,
                                 next_density, side_share, mirrored);
    if (!any(kept > 0.f)) break;
    throughput *= kept;
    const bool to_back = dot(next_direction, slot.normal) < 0.f;
    leaving_normal = to_back ? -slot.normal : slot.normal;
    origin = LeavingOrigin(position, SlotBehind(slot.kind, slot.normal, slot.face, next_direction) ? -normal : normal, surface_point.error_scale);
    direction = next_direction;
#else
    direction = CosineDirection(leaving_normal, next.x, next.y);
#endif
#if defined(RT_HIT_MATERIALS)
    cone = ScatteredCone(cone, next_density, 1.f, side_share);
#else
    cone = ScatteredCone(cone, max(dot(leaving_normal, direction), 0.f) / 3.14159265f * (through ? transmittance : (1.f - transmittance)), 1.f,
                         through ? transmittance : (1.f - transmittance));
#endif
#if defined(PATH_ROULETTE)
    if (roulette_runs && vertex < PATH_BOUNCES) roulette_ended = RouletteEnds(roulette_colour * throughput, vertex + 2u, seed, path, roulette_boost);
#endif
    SER_CHECK(1u)
  }
  SER_MARK(radiance)
  start_card = card_before;
  return radiance;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_PATH_HLSLI_
