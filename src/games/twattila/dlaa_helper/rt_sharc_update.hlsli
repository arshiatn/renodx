/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's update path (after rt_path.hlsli, with SHARC_UPDATE=1; rt_sharc.hlsli: compiled with NVIDIA's SHaRC
// 1.8.3 headers, not part of this file), RTX Remix's form [NV: dxvk-remix a437ee8c src\dxvk\shaders\rtx: RXu =
// pass\sharc\sharc_integrator_utilities.slangh, RXi = algorithm\integrator_indirect.slangh, RXg =
// pass\sharc\sharc_update_grid.slangh]. rt_sharc_bits.h has the other programs' forms.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_

#if defined(GI_RTXDI)
#error The cache's update is no ReSTIR GI pass: its paths have no roulette and no reservoir
#endif

#if defined(SHARC_ROOM)
#include SHARC_ROOM  // tests only (test/tw_sharc_update): a room of known own light, colour and sky, by formula
#endif

static const uint SHARC_BOUNCES = 4u;        // hits after the start, the last one stored too [NV: RXi:954, :967]

// The render pixel whose path updates the cache from block `cell` this frame: Remix's lattice, one jitter a frame for every
// block, the host's [NV: RXg:33-38]; SHARC_RANDOM_PIXEL: a random one of each block.
uint2 SharcUpdatePixel(uint2 cell) {
  if ((sharc_flags & SHARC_RANDOM_PIXEL) != 0u) {
    const float2 random = float2(Random(uint4(cell, frame, DIM_SHARC_PICK)), Random(uint4(cell, frame, DIM_SHARC_PICK + 1u)));
    return cell * sharc_downscale + min(uint2(random * sharc_downscale), sharc_downscale - 1u);
  }
  const float2 size = float2(width, height);
  return uint2((float2(cell) + sharc_jitter) * (size / ceil(size / sharc_downscale)));
}

// Light handed back to the surface met before (none: as it is): at most sharc_too_bright means of its voxel (0, or a voxel
// without light yet: no limit) [NV: RXu:94-121].
float3 SharcLimited(SharcState state, float3 light) {
#if SHARC_UPDATE
  if (sharc_too_bright <= 0.f || state.pathLength == 0u) return light;
  const SharcVoxelData voxel = SharcGetVoxelData(sharc_resolved, state.cacheIndices[0]);
  const float mean = SharcRadianceLuma(voxel.accumulatedRadiance);
  if (voxel.accumulatedSampleNum <= SHARC_SAMPLE_NUM_THRESHOLD || mean <= 1e-6f) return light;
  const float handed = SharcLuma(light * state.sampleWeights[0]);
  const float most = mean * sharc_too_bright;
#if defined(CONTROL_SHARC_COUNTS)
  InterlockedAdd(sharc_keys[SHARC_COUNTS], uint64_t(1));
  if (handed > most) InterlockedAdd(sharc_keys[SHARC_COUNTS + 1u], uint64_t(1));
#endif
  return (handed > most) ? light * (most / handed) : light;
#else
  return light;
#endif
}

// One path from the surface `camera` sees through render pixel `pixel` of the view `registers`, its random numbers `seed`'s
// (x, y, frame). Every hit is stored under its triangle's normal, as the reader asks. Its own light (the sun's and one
// torch's) goes to the surfaces before it alone, the start's is not made: a reader makes a hit's own light fresh [NV:
// RXu:300-311]. (A glow of the hit belongs to `own` too: a reader passes emissive 0.) SHaRC ends the path where a voxel
// answers or none is free, and spreads the light over frames. No roulette [NV:
// rtx_spatially_hashed_radiance_cache.cpp:181-182], no read of the cache by the reader's rules, no light from the screen.
// The light that arrives at the start is returned; without `writes` no buffer is touched and the path runs to its last hit.
float3 CacheUpdatePath(uint2 pixel, uint3 seed, float4 registers[4], float3 camera, bool writes) {
  const float3 shade = KeptShade();
  const bool whole = (sharc_flags & SHARC_WHOLE_LIGHT) != 0u;
  const SharcParameters sharc = Sharc();
  SharcState state;
  SharcInit(state);
  // The points of a pixel's ray keep clip.xy = ndc x clip.w.
  const float2 ndc = ((float2(pixel) + 0.5f) / float2(width, height) * 2.f - 1.f) * float2(1.f, -1.f);
  const float3 along = cross(registers[0].xyz - ndc.x * registers[3].xyz, registers[1].xyz - ndc.y * registers[3].xyz);
  float3 direction = normalize((dot(along, registers[3].xyz) < 0.f) ? -along : along);
  float3 origin = camera;
  float3 leaving_normal = 0.f;
  float3 throughput = 1.f;
  float3 arriving = 0.f;
#if defined(PATH_NEEAT)
  // The path tracer's cone, from the camera on, its pixel and a throughput of 1 [NV: RTXPT Rtxpt\Sharc\SharcIntegration.cpp:347-359 the
  // training runs the same path tracer; PathTracerSHaRC.hlsli:159-168]. These paths never vote (rt_neeat.hlsli, Build).
  PathCone cone = CameraCone();
  path_place.pixel = pixel;
#endif
  [loop]
  for (uint vertex = 0u; vertex <= SHARC_BOUNCES + 1u; ++vertex) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
    ray.TMax = SHARC_RAY_LENGTH;
    TRACE_SURFACE(query, ray)
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
      if (vertex != 0u) {
#if defined(SHARC_ROOM)
        const float3 sky = SharcInput(RoomSky());
#else
        // [OURS until R-2383 phase 2: the sky a path meets times the shades learned from the screen (light_kept). Remix reads the
        // scene's own sky light; the helper is not given the game's before that phase.]
        const float3 sky = SharcInput(SkyLight(direction, shade) * SkyCalibration(leaving_normal));
#endif
        arriving += throughput * sky;
        if (writes) {
          SharcUpdateMiss(sharc, state, SharcLimited(state, sky));
        }
      }
      break;
    }
    if (vertex > SHARC_BOUNCES) break;
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const SurfacePoint surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                                       query.CommittedObjectToWorld3x4(), direction);
    const float3 position = surface_point.position;
    const float3 normal = surface_point.face_normal;
#if defined(PATH_NEEAT)
    ConeReaches(query.CommittedRayT(), cone);
    path_place.cone = cone;
#endif
    const float transmittance = SurfaceTransmittance(records[record_index].z >> 16);
#if defined(SHARC_ROOM)
    const float3 colour = RoomColour(position);
#else
    const float3 colour = HitColour(position, normal);
#endif
    // The haze on this part: its own light to every surface before it, then its dimming, then the hit's light, RTX Remix's order [NV:
    // RXu:206-213]. A cell's light is clear up to its reader: that part is the reader's. Not through SharcUpdateHit's own light, whose
    // weight has the dimming in it already; no SharcLimited (Remix has none on it).
    if (vertex != 0u) {
      const FogOnWay fog = FogBetween(origin, position, false);
      const float3 haze = SharcInput(fog.light);
      arriving += throughput * haze;
      throughput *= fog.left;
      if (writes && (path_flags & PATH_REFLECT_FOG) != 0u) {
        SharcUpdateMiss(sharc, state, haze);  // adds light, counts no sample
        SharcSetThroughput(state, fog.left);
      }
    }
    float3 own = 0.f;
    if (vertex != 0u || whole) {
#if defined(SHARC_ROOM)
      own = SharcInput(RoomLight(position));
#else
      own = SharcInput(UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), normal,
                                   colour, transmittance, uint4(seed, DIM_SHARC_LIGHTS + vertex * 2u)));
#endif
    }
    if (vertex != 0u) arriving += throughput * own;
    if (writes) {
      const float3 handed = SharcLimited(state, own);
      const SharcHitData hit = MakeSharcHit(position, normal, whole ? 0.f : handed, SharcDemodulation(colour));
      if (!SharcUpdateHit(sharc, state, hit, whole ? handed : 0.f, Random(uint4(seed, DIM_SHARC_HIT + vertex * 2u)))) break;
      SharcSetThroughput(state, colour);
    }
    if (vertex == SHARC_BOUNCES && (sharc_flags & SHARC_LAST_RAY) == 0u) break;
    throughput *= colour;
    // [OURS until R-2386: a leaf or cloth passes a fixed share of the paths to its far side (SurfaceTransmittance), as the paths
    // that read the cache do. Remix asks the hit's material, which the ray scene's records do not hold.]
    const bool through = transmittance > 0.f && Random(uint4(seed, DIM_SHARC_THROUGH + vertex * 2u)) < transmittance;
    leaving_normal = through ? -normal : normal;
    origin = LeavingOrigin(position, leaving_normal, surface_point.error_scale);
    direction = CosineDirection(leaving_normal, Random(uint4(seed, DIM_SHARC_DIRECTION + vertex * 2u)),
                                Random(uint4(seed, DIM_SHARC_DIRECTION + vertex * 2u + 1u)));
#if defined(PATH_NEEAT)
    const float scatter_share = through ? transmittance : (1.f - transmittance);
    cone = ScatteredCone(cone, max(dot(leaving_normal, direction), 0.f) / 3.14159265f * scatter_share, 1.f, scatter_share);
#endif
  }
  return arriving;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_
