/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch light for smoke, a store of light in space (bridge v75; rt_d3d12.hpp RecordSmokeLight): a thread a cell. In each frame the
// light at one random point of the cell, with one shadow ray, averaged over 128 frames [NV: RTX Remix a437ee8 volumetrics/
// volume_integrate.slangh:80-127 the point, and its volume integrator's weight and limit]. Every torch that reaches the point's
// piece of ground is added up, none is left to chance [NV: dx12_forest_ray_tracing 86e32b7 froxel_sampling.h:141-191: a pick there
// reads as salt and pepper]; the ray goes to one of them, picked by its share of the sum, whose answer stands for all [Lin, Wyman,
// Yuksel 2021, "Fast Volume Rendering with Spatiotemporal Reservoir Resampling": the visibility alone is sampled].
// Beside it the same average without the shadows: the game's smoke takes the share that arrives out of the two and lays it on its own torches'
// light, added up at the puff's own place (../rt_smoke_light.hlsli) [Heitz, Hill, McGuire 2018, eq. 25].
// Real torches have no end, so no ground cell can add them up: the light cell beside the point has picked one for it [NV: RTXDI remix branch
// volume_integrator.slangh:28-85, :155-206], and the store holds their whole light, the fog on its way in it.
// The sun's share is kept the same way: one ray a frame from the cell's same point, and beside its average the average of the samples there were.
// Build (build.ps1, with its RTXDI copy: the torches' list is its builds'): dxc -T cs_6_5 -D PATH_REGIR -Fh rt_smoke_light.h
// -Vn RT_SMOKE_LIGHT; with -T cs_6_9 -D OPACITY_MICROMAPS RT_SMOKE_LIGHT_OMM. A plain .hlsl: the add-on's CMake glob builds every
// *.cs_6_5.hlsl here, without RTXDI's include path.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_smoke_light.hlsli"

// rt_d3d12.hpp SmokeLightPass (b1, the dispatch's root constants).
cbuffer SmokeLightPass : register(b1) {
  uint3 smoke_cells;        // across, down, slices
  uint smoke_pass;          // bit 0 the set written; 2 the other one is last frame's; SMOKE_PASS_*
  float2 torch_grid_eye;    // the eye from the torch grid's first corner, x and z (metres)
  float smoke_near;         // the camera's near plane (metres)
  float smoke_range;        // metres behind it
};
// The last frame's (b2): rows 0, 1 and 3 of its view-projection for places from this frame's eye, and its near plane.
cbuffer SmokeLightLast : register(b2) {
  float4 smoke_last_rows[3];
  float smoke_last_near;
  uint2 fog_cells;  // the light cells across and down (real torches)
};
#define FOG_CELLS_READ
#include "./rt_fog_cells.hlsli"

RWTexture2DArray<float4> smoke_light[2] : register(u0, space4);
RWTexture2DArray<unorm float> smoke_age[2] : register(u2, space4);
RWTexture2DArray<float2> smoke_all[2] : register(u4, space4);

static const float SMOKE_HISTORY_OFFSET = 5.f;     // [NV: its volume_integrator historyAgeOffset]
static const float SMOKE_BRIGHTEST = 1000.f;       // [NV: rtx_global_volumetrics.h froxelFireflyFilteringLuminanceThreshold]

// rt_d3d12.hpp's.
static const uint SMOKE_PASS_TORCHES = 4u;    // the torches' grid is there
static const uint SMOKE_PASS_SUN = 8u;        // the sun's share is asked
static const uint SMOKE_PASS_SUN_ALONE = 16u;  // the arrays hold it alone: x the share, y its samples
static const uint SMOKE_PASS_REAL = 32u;      // the torches are real ones, from the light cells: their whole light, and beside it its samples

static const uint DIM_SMOKE_LIGHT_POINT = 51u << 12;
static const uint DIM_SMOKE_LIGHT_PICK = 52u << 12;

// Under the ground is no place for smoke: no sample, neither lit nor dark [NV: dx12_forest_ray_tracing 86e32b7 fog_common.h:98-100, :322-323, the
// terrain alone]. The way out meets the ground's FRONT: the game winds it front down (8,068 of 8,068 places in five recorded frames); its houses
// are open, one-sided shells, so nothing else may be told by its side.
bool UnderGround(uint record, bool front) { return ((records[record].z >> 16u) & (RECORD_MASKED | RECORD_GROUND)) == RECORD_GROUND && front; }

// The ray to a lamp `way` away, `lamp_distance` metres, from the place `at` of the air. As the fog's own ray to a torch (rt_fog.cs_6_5.hlsl
// FogLightAt): no smoke stops it, grass only at Every Ray (SceneRays). To its nearest hit, which tells a place under the ground.
RayDesc LampRay(float3 at, float3 way, float lamp_distance) {
  RayDesc ray;
  ray.Origin = at;
  ray.Direction = way / lamp_distance;
  ray.TMin = 0.f;
  ray.TMax = VisibilityReach(lamp_distance, SHADE_RAY_OFFSET);
  return ray;
}

[numthreads(16, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= smoke_cells)) return;
  const float3 cells = (float3)smoke_cells;
  const float3 camera = sun[uint2(1, 0)].xyz;
  const uint2 cell_seed = uint2(id.x, id.y + id.z * smoke_cells.y);
  fade_pixel = id.xy;  // a column of cells has the one number (rt_fog_cells.hlsl)
  const uint3 point_random = Pcg4d(uint4(cell_seed, frame, DIM_SMOKE_LIGHT_POINT)).xyz >> 8u;
  const float3 at = SmokeCellPlace((float3(id) + (float3)point_random * exp2(-24.f)) / cells, camera, view_projection[0], view_projection[1],
                                   view_projection[3], smoke_near, smoke_range);
  float3 light = 0.f;  // its brightness, Co and Cg
  float whole = 0.f;  // the brightness of the point's torches without their shadows
  const float2 ground = floor((at.xz + torch_grid_eye) / TORCH_GRID_CELL);
  if ((smoke_pass & SMOKE_PASS_TORCHES) != 0u && all(ground >= 0.f) && all(ground < (float)TORCH_GRID_CELLS)) {
    const uint ground_cell = (uint)ground.y * TORCH_GRID_CELLS + (uint)ground.x;
    const uint end = torch_grid_starts[ground_cell + 1u];
    float u = Random(uint4(cell_seed, frame, DIM_SMOKE_LIGHT_PICK));
    float total = 0.f;
    float picked_weight = 0.f;
    float3 picked_light = 0.f;
    float3 picked_way = 0.f;
    [loop]
    for (uint entry = torch_grid_starts[ground_cell]; entry < end; ++entry) {
      const ListedLight torch = ListedLightOf(torch_grid_torches[entry], false);
      const float3 way = torch.place.xyz - at;
      const float3 torch_light = torch.colour * TorchFalloff(torch, length(way));
      const float weight = dot(torch_light, float3(0.2126f, 0.7152f, 0.0722f));
      if (weight <= 0.f) continue;
      total += weight;
      const float keep = weight / total;
      if (u < keep) {
        picked_weight = weight;
        picked_light = torch_light;
        picked_way = way;
        u /= keep;
      } else {
        u = (u - keep) / (1.f - keep);
      }
    }
    if (picked_weight > 0.f) {
      const float light_distance = length(picked_way);
      const float wall_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
      const float brightness = total * ((wall_scale > 0.f) ? wall_scale : 1.f);
      const float held = min(brightness, SMOKE_BRIGHTEST) / max(brightness, 1e-30f);
      if (light_distance > 1e-3f) {
        const RayDesc ray = LampRay(at, picked_way, light_distance);
        TRACE_NEAREST_REACHING(query, ray, SceneRays())
        bool in_air = true;
        if (query.CommittedStatus() == COMMITTED_NOTHING) {
          // The brightness is the number `whole` takes too, so both averages round alike in their half floats: where no torch is hidden their
          // quotient stays 1. Out of three colours, each with a rounding of its own, it came to .976.
          const float3 colour = picked_light * (total * held / picked_weight);
          light = float3(total * held, 0.5f * (colour.r - colour.b), 0.5f * colour.g - 0.25f * (colour.r + colour.b));
        } else if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {  // a flat soldier's card hides the torch too, and is no ground
          in_air = !UnderGround(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedTriangleFrontFace());
        }
        if (in_air) whole = total * held;  // a blocked ray keeps it: that is the shadow
      }
    }
  } else if ((smoke_pass & SMOKE_PASS_REAL) != 0u) {
    // The torch of the light cell at or beside the point: its light at the point itself, over its chance, with one ray [NV: RTXDI remix branch
    // volume_integrator.slangh:28-85, :155-206]. The final picks, after the neighbours' [NV: dxvk-remix a437ee8 rtx_global_volumetrics.cpp:750-771].
    whole = 1.f;  // a frame of the mean, also where the cell picked none; only the ray to a pick finds out a point under the ground
    float4 right, up;
    FogCellRows(view_projection[0], view_projection[1], view_projection[3], right, up);
    const float3 size = float3(FogCells());
    const float3 around = (float3)(Pcg4d(uint4(cell_seed, frame, DIM_SMOKE_LIGHT_PICK)).xyz >> 8u) * exp2(-24.f) * 2.f - 1.f;
    const float3 found = floor(SmokeCellOf(at, right, up, view_projection[3], smoke_near, FOG_CELL_RANGE) * size + around);
    const FogPick pick = UnpackFogPick(fog_picks[1][FogCellIndex(uint3(clamp(found, 0.f, size - 1.f)))]);
    // Before the first cell the first one's, past the last none [NV: volume_integrator.slangh:166, :177: a whole number without a sign, a read outside is 0].
    if (all(found < size) && pick.torch != FOG_NO_TORCH && pick.torch < listed_lights && pick.weight > 0.f) {
      const ListedLight torch = ListedLightOf(pick.torch, false);
      const float3 way = FogLampPoint(torch, at, pick.uv) - at;
      const float lamp_distance = length(way);
      const float wall_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
      float3 colour = FogLightOn(torch, at, pick.uv) * pick.weight;
      colour *= TorchSampleShare(colour * ((wall_scale > 0.f) ? wall_scale : 1.f)) * SMOKE_REAL_UNIT;  // [NV: rtx_global_volumetrics.h:108, on the walls' light]
      bool seen = true;
      if (lamp_distance > LIGHT_RAY_FLOOR) {
        const RayDesc ray = LampRay(at, way, lamp_distance);
        TRACE_NEAREST_REACHING(query, ray, SceneRays())
        seen = query.CommittedStatus() == COMMITTED_NOTHING;  // a flat soldier's card hides the torch too, and is no ground
        if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT && UnderGround(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedTriangleFrontFace())) whole = 0.f;
      }
      if (seen) {
        light = float3(dot(colour, float3(0.2126f, 0.7152f, 0.0722f)), 0.5f * (colour.r - colour.b), 0.5f * colour.g - 0.25f * (colour.r + colour.b));
      }
    }
  }
  // No number at all: no sample, for both averages. One alone would stay not a number while the camera stands, and smoke there would have all of its
  // light through a wall [NV: RTXDI remix branch volume_integrator.slangh:77-82, sanitize: a rare NaN would stay in the volume and spread].
  if (!all(isfinite(float4(light, whole)))) {
    light = 0.f;
    whole = 0.f;
  }
  // The sun: a ray from the same point in a random direction of its disk [NV: RTX Remix a437ee8 volume_integrator_helpers.slangh:11-37,
  // distant_light.slangh:61-92]. No smoke stops it, as there: the game's shader darkens a puff by its own thickness.
  float2 sunlit = 0.f;  // the share that arrives, and 1 where there was a sample
  if ((smoke_pass & SMOKE_PASS_SUN) != 0u) {
    sunlit = 1.f;
    const float4 toward_sun = sun[uint2(0, 0)];
    if (toward_sun.w != 0.f) {
      const float2 disk = (float2)(Pcg4d(uint4(cell_seed, frame, DIM_SMOKE_LIGHT_POINT + 1u)).xy >> 8u) * exp2(-24.f);
      RayDesc ray;
      ray.Origin = at;
      ray.Direction = normalize(toward_sun.xyz + DiskPoint(toward_sun.xyz, sun_cone, disk));
      ray.TMin = 0.f;
      ray.TMax = AIR_SUN_RANGE;
      sun_cards_only = true;  // SunCardsBlock below asks the flat soldiers' own cards, turned to the sun
      TRACE_NEAREST_REACHING(sun_query, ray, SUN_RAYS_GRASS_APART)
      sun_cards_only = false;
      if (sun_query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        sunlit = UnderGround(sun_query.CommittedInstanceID() + sun_query.CommittedGeometryIndex(), sun_query.CommittedTriangleFrontFace()) ? 0.f : float2(0.f, 1.f);
      } else if (SunCardsBlock(at, ray.Direction, AIR_SUN_RANGE)) {
        sunlit.x = 0.f;
      }
    }
  }
  const bool sun_alone = (smoke_pass & SMOKE_PASS_SUN_ALONE) != 0u;
  float4 stored = (sun_alone ? float4(sunlit, 0.f, 0.f) : float4(light, sunlit.x));
  float2 samples = float2(whole, sunlit.y);
  const uint set = smoke_pass & 1u;
  float age = 0.f;
  if ((smoke_pass & 2u) != 0u) {
    // Where the cell's middle was in the last frame's store. RTX Remix also moves it by up to 0.025 cells "to break up lumpy signal caused
    // by restir" [NV: RTXDI remix branch volume_integrator.slangh:98]; this store has no ReSTIR, each cell picks anew in every frame. Real
    // torches come from such picks: the move works only through a smooth read, this one is sharp [OURS OP-443].
    // SMOKE_HERS_MEMORY (tests): her pair whole, x and y moved [NV: volume_lighting.slangh:299-304] and the smooth read [NV: volume_integrator.slangh:98-125].
    float3 last = SmokeCellOf(SmokeCellPlace((float3(id) + 0.5f) / cells, camera, view_projection[0], view_projection[1], view_projection[3], smoke_near, smoke_range),
                                    smoke_last_rows[0], smoke_last_rows[1], smoke_last_rows[2], smoke_last_near, smoke_range);
#if defined(SMOKE_HERS_MEMORY)
    last.xy = saturate(last.xy + ((float2)(Pcg4d(uint4(cell_seed, frame, DIM_SMOKE_LIGHT_PICK + 1u)).xy >> 8u) * exp2(-24.f) - 0.5f) * 0.05f / cells.xy);
#endif
    if (all(last > 0.f) && all(last < 1.f)) {
      const float3 place = last * cells;
      float4 kept = 0.f;
      float2 kept_samples = 0.f;
#if defined(SMOKE_HERS_MEMORY)
      kept = SmokeStoredAt(1u - set, last, cells.z, kept_samples);
#else
      // A camera that stands: the cell's own texel, so no read adds up a rounding. Within the smooth sampler's own step [Microsoft: d3d12.h
      // D3D12_SUBTEXEL_FRACTIONAL_BIT_COUNT 8].
      [branch]
      if (all(abs(place - (float3(id) + 0.5f)) < exp2(-8.f))) {
        kept = smoke_light_read[1u - set][id];
        kept_samples = smoke_all_read[1u - set][id];
      } else {
        kept = SmokeKept(1u - set, place, cells, kept_samples);
      }
#endif
      age = min(SmokeAgeOf(1u - set, last, cells.z) + 1.f, (float)SMOKE_HISTORY_FRAMES);
      if (age > 1.f) {
        stored = lerp(kept, stored, 1.f / (age + SMOKE_HISTORY_OFFSET));
        samples = lerp(kept_samples, samples, 1.f / (age + SMOKE_HISTORY_OFFSET));
      }
    }
  }
  smoke_light[set][id] = StoredHalf(stored);
  smoke_age[set][id] = age / (float)SMOKE_HISTORY_FRAMES;
  smoke_all[set][id] = StoredHalf(samples.xyxy).xy;
}
