/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's update paths (after rt_path.hlsli, with SHARC_UPDATE=1): rt_sharc_update.hlsl's update dispatch
// and the paths' combined dispatch (rt_path.cs_6_5.hlsl SHARC_COMBINED, Remix Medium's update and query in one) both run
// them on the update grid's cells (rt_camera.hlsli sharc_update_*; rt_d3d12.hpp sharc_grid_).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_

static const uint SHARC_BLOCK = 5u;   // rt_d3d12.hpp SHARC_UPDATES[0]: the guide's 5 x 5 block, 4% of the texels a frame
static const uint SHARC_BOUNCES = 4u;

// A cell's bounce texel: Remix's jittered lattice, (cell + jitter) x the texels a cell spans, the jitter one a frame for
// every cell and the scale from the host [RX: sharc_update_grid.slangh:37; rtx_spatially_hashed_radiance_cache.cpp
// :185-225]; else the guide's one random texel of its 5 x 5 block a frame [NV: SHARC docs\Integration.md:98; RTXPT
// Rtxpt\Sharc\SharcIntegration.cpp:338-339].
uint2 SharcUpdateTexel(uint2 cell) {
  if ((sharc_update_flags & SHARC_UPDATE_LATTICE) != 0u) {
    return uint2((float2(cell) + float2(sharc_update_jitter_x, sharc_update_jitter_y)) * float2(sharc_update_scale_x, sharc_update_scale_y));
  }
  const uint2 pick = min(uint2(float2(Random(uint4(cell, frame, DIM_SHARC_PICK)), Random(uint4(cell, frame, DIM_SHARC_PICK + 1u))) * SHARC_BLOCK),
                         SHARC_BLOCK - 1u);
  return cell * SHARC_BLOCK + pick;
}

// One update path from bounce texel `id`: NVIDIA's start record first, the texel's surface with its own sun and local
// lights (its direct light) [NV: NRD-Sample Shaders\SharcUpdate.cs.hlsl:117-124; RTXPT Shaders\IntroSample\SHaRCUpdate.hlsl
// :97-108; RX: sharc_integrator_utilities.slangh:307-311, the primary vertex a real record], with the functions the
// path uses at an unseen surface below; its transmittance 0 (the texel has no record: the screen's leaf and thin flags
// are not in the paths' inputs). Without it (RENODX_TW_SHARC_NO_START_RECORD, recorder builds) the path starts at its
// first ray's hit, the form before. Then up to SHARC_BOUNCES rays; each surface adds its light to its voxel: where the
// screen knows the surface its light (the path ends there), else the sun's and the local lights' (rt_path's unseen
// surfaces) and the path goes on (or SHaRC ends it on the cache's own light); a ray that escapes brings the sky's
// (PathRadiance's: SkyLight of KeptShade, calibrated at the surface it left). It runs once the sun's light is known
// (light_kept[1], as PathRadiance's cache adds). Every record counted with the path at its start (SharcCountRecord).
void SharcUpdatePath(uint2 id) {
  const float4 shade = float4(KeptShade(), light_kept[1].w);  // w: the sun's light known
  if (id.x >= bounce_width || id.y >= bounce_height || shade.w <= 0.f) return;
  float3 normal;
  float3 origin;
  const float4 position = TexelSurface(id, normal, origin);
  if (position.w <= 0.f) return;
  const SharcParameters sharc = Sharc();
  SharcState state;
  SharcInit(state);
  if ((sharc_update_flags & SHARC_UPDATE_NO_START_RECORD) == 0u) {
    const float3 albedo = HitAlbedo(position.xyz, normal);
    const float offset = SurfaceOffset(distance(position.xyz, Camera()));
    const float3 direct = UnseenLight(origin, position.xyz - normal * offset, normal, albedo, 0.f, uint4(id, frame, DIM_SHARC_START_LIGHTS));
    const SharcHitData start_hit = {position.xyz, normal};
    SharcCountRecord(true);
    if (!SharcUpdateHit(sharc, state, start_hit, SharcInput(direct), Random(uint4(id, frame, DIM_SHARC_START)))) return;
    SharcSetThroughput(state, albedo);
  }
  float3 direction = CosineDirection(normal, Random(uint4(id, frame, DIM_SHARC_FIRST)), Random(uint4(id, frame, DIM_SHARC_FIRST + 1u)));
  float3 leaving_normal = normal;
  [loop]
  for (uint vertex = 0u; vertex < SHARC_BOUNCES; ++vertex) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
    ray.TMax = bounce_range;
    TRACE_SURFACE(query, ray)
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
      SharcUpdateMiss(sharc, state, SharcInput(SkyLight(direction, shade.rgb) * SkyCalibration(leaving_normal)));
      break;
    }
    const float3 hit = origin + direction * query.CommittedRayT();
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const float3 hit_normal = HitNormal(record_index, query.CommittedPrimitiveIndex(), direction, query.CommittedObjectToWorld3x4());
    const SharcHitData sharc_hit = {hit, hit_normal};
    float3 known;
    if (HitLight(hit, hit_normal, known)) {
      SharcCountRecord(false);
      SharcUpdateHit(sharc, state, sharc_hit, SharcInput(known), Random(uint4(id, frame, DIM_SHARC_HIT + vertex * 2u)));
      break;
    }
    const float3 albedo = HitAlbedo(hit, hit_normal);
    const float offset = SurfaceOffset(distance(hit, Camera()));
    const uint record_flags = records[record_index].z >> 16;
    const float transmittance = ((record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED) ? LEAF_TRANSMITTANCE : (((record_flags & RECORD_THIN) != 0u) ? THIN_TRANSMITTANCE : 0.f);
    const float3 surface = hit + hit_normal * offset;
    const float3 direct = UnseenLight(surface, hit - hit_normal * offset, hit_normal, albedo, transmittance,
                                       uint4(id, frame, DIM_SHARC_LIGHTS + vertex * 2u));
    SharcCountRecord(false);
    if (!SharcUpdateHit(sharc, state, sharc_hit, SharcInput(direct), Random(uint4(id, frame, DIM_SHARC_HIT + vertex * 2u)))) break;
    SharcSetThroughput(state, albedo);
    origin = LeavingOrigin(hit, hit_normal);
    leaving_normal = hit_normal;
    direction = CosineDirection(hit_normal, Random(uint4(id, frame, DIM_SHARC_DIRECTION + vertex * 2u)), Random(uint4(id, frame, DIM_SHARC_DIRECTION + vertex * 2u + 1u)));
  }
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_
