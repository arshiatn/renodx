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
// Build (build.ps1, with its RTXDI copy: the torches' list is its builds'): dxc -T cs_6_5 -D PATH_REGIR -Fh rt_smoke_light.h
// -Vn RT_SMOKE_LIGHT; with -T cs_6_9 -D OPACITY_MICROMAPS RT_SMOKE_LIGHT_OMM. A plain .hlsl: the add-on's CMake glob builds every
// *.cs_6_5.hlsl here, without RTXDI's include path.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_smoke_light.hlsli"

// rt_d3d12.hpp SmokeLightPass (b1, the dispatch's root constants).
cbuffer SmokeLightPass : register(b1) {
  uint3 smoke_cells;        // across, down, slices
  uint smoke_pass;          // bit 0 the set written, bit 1 the other one is last frame's
  float2 torch_grid_eye;    // the eye from the torch grid's first corner, x and z (metres)
  float smoke_near;         // the camera's near plane (metres)
  float smoke_range;        // metres behind it
};
// The last frame's (b2): rows 0, 1 and 3 of its view-projection for places from this frame's eye, and its near plane.
cbuffer SmokeLightLast : register(b2) {
  float4 smoke_last_rows[3];
  float smoke_last_near;
};

RWTexture2DArray<float4> smoke_light[2] : register(u0, space4);
RWTexture2DArray<unorm float> smoke_age[2] : register(u2, space4);
RWTexture2DArray<float> smoke_all[2] : register(u4, space4);
// The torches by the ground they reach (rt_light_list.hpp TorchGrid): cell n's are entries starts[n] to starts[n + 1] of the
// other buffer, each a torch's number in the frame's list, in the list's order.
Buffer<uint> torch_grid_starts : register(t4, space4);
Buffer<uint> torch_grid_torches : register(t5, space4);

static const uint TORCH_GRID_CELLS = 160u;    // rt_light_list.hpp
static const float TORCH_GRID_CELL = 16.f;    // metres

static const float SMOKE_HISTORY_OFFSET = 5.f;     // [NV: its volume_integrator historyAgeOffset]
static const float SMOKE_BRIGHTEST = 1000.f;       // [NV: rtx_global_volumetrics.h froxelFireflyFilteringLuminanceThreshold]

static const uint DIM_SMOKE_LIGHT_POINT = 51u << 12;
static const uint DIM_SMOKE_LIGHT_PICK = 52u << 12;

// The game's own light of `torch` at `distance` metres, without a surface's angle.
float TorchFalloff(ListedLight torch, float light_distance) {
  const float falloff = saturate(1.f - (light_distance / max(torch.place.w, 1e-3f)));
  return ((torch.kind & LIGHT_LINEAR) != 0u) ? falloff : (falloff * falloff);
}

[numthreads(16, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id >= smoke_cells)) return;
  const float3 cells = (float3)smoke_cells;
  const float3 camera = sun[uint2(1, 0)].xyz;
  const uint2 cell_seed = uint2(id.x, id.y + id.z * smoke_cells.y);
  const uint3 point_random = Pcg4d(uint4(cell_seed, frame, DIM_SMOKE_LIGHT_POINT)).xyz >> 8u;
  const float3 at = SmokeCellPlace((float3(id) + (float3)point_random * exp2(-24.f)) / cells, camera, view_projection[0], view_projection[1],
                                   view_projection[3], smoke_near, smoke_range);
  float3 light = 0.f;  // its brightness, Co and Cg
  float whole = 0.f;  // the brightness of the point's torches without their shadows
  const float2 ground = floor((at.xz + torch_grid_eye) / TORCH_GRID_CELL);
  if (all(ground >= 0.f) && all(ground < (float)TORCH_GRID_CELLS)) {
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
        // As the fog's own ray to a torch (rt_fog.cs_6_5.hlsl FogLightAt): nothing of grass or smoke stops it. To its nearest hit.
        RayDesc ray;
        ray.Origin = at;
        ray.Direction = picked_way / light_distance;
        ray.TMin = 0.f;
        ray.TMax = VisibilityReach(light_distance, SHADE_RAY_OFFSET);
        TRACE_NEAREST_REACHING(query, ray, NO_GRASS_SMOKE)
        bool in_air = true;
        if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
          // The brightness is the number `whole` takes too, so both averages round alike in their half floats: where no torch is hidden their
          // quotient stays 1. Out of three colours, each with a rounding of its own, it came to .976.
          const float3 colour = picked_light * (total * held / picked_weight);
          light = float3(total * held, 0.5f * (colour.r - colour.b), 0.5f * colour.g - 0.25f * (colour.r + colour.b));
        } else {
          // Under the ground is no place for smoke: no sample, neither lit nor dark [NV: dx12_forest_ray_tracing 86e32b7 fog_common.h:99-100,
          // :322-323, the terrain alone]. The way out meets the ground's FRONT: the game winds it front down (8,068 of 8,068 places in five
          // recorded frames); its houses are open, one-sided shells, so nothing else may be told by its side.
          const uint kind = records[query.CommittedInstanceID() + query.CommittedGeometryIndex()].z >> 16u;
          in_air = (kind & (RECORD_MASKED | RECORD_GROUND)) != RECORD_GROUND || !query.CommittedTriangleFrontFace();
        }
        if (in_air) whole = total * held;  // a blocked ray keeps it: that is the shadow
      }
    }
  }
  // No number at all: no sample, for both averages. One alone would stay not a number while the camera stands, and smoke there would have all of its
  // light through a wall [NV: RTXDI remix branch volume_integrator.slangh:77-82, sanitize: a rare NaN would stay in the volume and spread].
  if (!all(isfinite(float4(light, whole)))) {
    light = 0.f;
    whole = 0.f;
  }
  const uint set = smoke_pass & 1u;
  float age = 0.f;
  if ((smoke_pass & 2u) != 0u) {
    // Where the cell's middle was in the last frame's store. RTX Remix also moves it by up to 0.025 cells "to break up lumpy signal caused
    // by restir" [NV: RTXDI remix branch volume_integrator.slangh:98]; this store has no ReSTIR, each cell picks anew in every frame.
    const float3 last = SmokeCellOf(SmokeCellPlace((float3(id) + 0.5f) / cells, camera, view_projection[0], view_projection[1], view_projection[3], smoke_near, smoke_range),
                                    smoke_last_rows[0], smoke_last_rows[1], smoke_last_rows[2], smoke_last_near, smoke_range);
    if (all(last > 0.f) && all(last < 1.f)) {
      const float3 place = last * cells;
      float3 kept = 0.f;
      float kept_whole = 0.f;
      // A camera that stands: the cell's own texel, so no read adds up a rounding. Within the smooth sampler's own step [Microsoft: d3d12.h
      // D3D12_SUBTEXEL_FRACTIONAL_BIT_COUNT 8].
      [branch]
      if (all(abs(place - (float3(id) + 0.5f)) < exp2(-8.f))) {
        kept = smoke_light_read[1u - set][id].rgb;
        kept_whole = smoke_all_read[1u - set][id];
      } else {
        kept = SmokeKept(1u - set, place, cells, kept_whole);
      }
      age = min(SmokeAgeOf(1u - set, last, cells.z) + 1.f, (float)SMOKE_HISTORY_FRAMES);
      if (age > 1.f) {
        light = lerp(kept, light, 1.f / (age + SMOKE_HISTORY_OFFSET));
        whole = lerp(kept_whole, whole, 1.f / (age + SMOKE_HISTORY_OFFSET));
      }
    }
  }
  smoke_light[set][id] = StoredHalf(float4(light, 1.f));
  smoke_age[set][id] = age / (float)SMOKE_HISTORY_FRAMES;
  smoke_all[set][id] = StoredHalf(whole.xxxx).x;
}
