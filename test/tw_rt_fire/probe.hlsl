/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's own shaders. Light: what NVIDIA's sampler and triangle light give an open floor from the list the fire passes
// wrote. Rays: what a path's rays that meet the fire bring there, alone or weighed against light samples. Glow: a triangle's
// mean weight from very many points. Weigh: the fire formula at a point, for the game's own shaders beside it.
cbuffer Paths : register(b3) {  // rt_camera.hlsli's last two
  float neeat_firefly_threshold;
  float neeat_firefly_training;
};
#define CACHE_PATH false  // rt_camera.hlsli: no path here fills the light cache
#if defined(PATH_FIRES)
// The helper's own picks and weights at a path's hit, as rt_path.hlsli's builds have them. PROBE_FIRES: 1 NVIDIA's exact weights, 3 her faster ones.
static const uint LIGHTS_FIRES = 1u;
static const uint LIGHTS_FIRES_APPROXIMATE = 2u;
static const uint lights_in_bounce = PROBE_FIRES;
#endif
#include "../../src/games/twattila/dlaa_helper/rt_neeat.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_fire_hits.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_fire_inputs.hlsli"

#define PROBE_BOTH_SIDES 1
#define PROBE_CLUSTER_CHANCE 2
#define PROBE_MESH_ENTRY 3

cbuffer Probe : register(b0) {
  uint probe_count;
  uint probe_samples;
  uint probe_seed;
  uint probe_twins_kept;  // a fault: a twin gives its light beside its triangles
  uint probe_ways;        // Rays: tests.cpp Ways
  uint probe_triangles;   // Rays, Glow: a slot's
  uint probe_slots;       // Rays: the first so many
  float probe_time;       // Glow: the game's seconds
};

StructuredBuffer<float4> probe_floor : register(t0);  // places; the normal is +y
StructuredBuffer<float2> probe_shares : register(t1);  // fire_torch_shares
// The triangles' light, the torches', the worst of a light's chance over what the sampler says of that light, the picks that
// came through a cluster.
RWStructuredBuffer<float4> probe_light : register(u0);

[numthreads(64, 1, 1)]
void Light(uint id : SV_DispatchThreadID) {
  if (id >= probe_count) return;
  const float3 position = probe_floor[id].xyz;
  const LightSampler light_sampler = NeeatSampler(uint2(0u, 0u), false);
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(uint2(id, probe_seed), 1u, 7u);
  float4 sum = 0.f;
  if (light_sampler.IsEmpty()) {
    probe_light[id] = 0.f;
    return;
  }
  for (uint index = 0u; index < probe_samples; ++index) {
    float chance;
    uint light = light_sampler.SampleGlobal(NeeatRandom(rng), chance);
    const float random_member = NeeatRandom(rng);
    const float2 random_place = float2(NeeatRandom(rng), NeeatRandom(rng));
    const bool through_cluster = PolymorphicLight::DecodeType(neeat_lights[light]) == PolymorphicLightType::kLightCluster;
#if PROBE_FAULT == PROBE_CLUSTER_CHANCE
    float unused = chance;
    LightCluster::MaybeUnwrap(neeat_lights, light, unused, random_member);
#else
    LightCluster::MaybeUnwrap(neeat_lights, light, chance, random_member);
#endif
    if (through_cluster) sum.w += 1.f;
    sum.z = max(sum.z, abs(light_sampler.SampleGlobalPDF(light) / chance - 1.f));
    const PolymorphicLightInfoFull record = light_sampler.LoadLight(light);
    if (PolymorphicLight::DecodeType(record) == PolymorphicLightType::kTriangle) {
      TriangleLight triangle_light = TriangleLight::Create(record);
      PolymorphicLightSample light_sample = triangle_light.CalcSample(random_place, position);
#if PROBE_FAULT == PROBE_BOTH_SIDES
      if (!(light_sample.SolidAnglePdf > 0.f)) {
        triangle_light.normal = -triangle_light.normal;
        light_sample = triangle_light.CalcSample(random_place, position);
      }
#endif
      if (!(light_sample.SolidAnglePdf > 0.f)) continue;
      const float n_dot_l = max(normalize(light_sample.Position - position).y, 0.f);
      sum.x += light_sample.Radiance.r * n_dot_l / (K_PI * light_sample.SolidAnglePdf * chance);
      continue;
    }
    // The game's light (rt_scene.hlsli LightArriving): what the torch's fire does not give.
    const float kept = (probe_twins_kept != 0u) ? 1.f : 1.f - probe_shares[light].x;
    const FireTorch torch = FireTorchAt(light);
    const float light_distance = length(torch.place - position);
    const float falloff = saturate(1.f - light_distance / torch.reach);
    sum.y += kept * torch.colour.r * falloff * (((torch.kind & LIGHT_LINEAR) != 0u) ? 1.f : falloff) * max(torch.place.y - position.y, 0.f) / (light_distance * chance);
  }
  probe_light[id] = float4(sum.xy / (float)probe_samples, sum.zw);
}

StructuredBuffer<uint4> probe_entries : register(t3);  // fire_entries

#if defined(PATH_FIRES)
// A white floor, as a hit that takes the walls' light alone (rt_slot_light.hlsli SlotTorches).
struct FloorFires {
  float3 position;
  float3 normal;
  float3 LightAt(uint light, float2 random, out float3 light_point, out float point_chance) {
    light_point = 0.f;
    point_chance = 1.f;
    if (light < neeat_control[0].AnalyticLightCount) return 0.f;
    return FireArriving(light, position, random, FireDiffuseScale(), light_point, point_chance) * saturate(dot(normal, normalize(light_point - position)));
  }
};
#endif

// The light samples' part and the rays' of the same light, for a white floor whose next ray leaves by its cosine.
[numthreads(64, 1, 1)]
void Rays(uint id : SV_DispatchThreadID) {
  if (id >= probe_count) return;
  const float3 position = probe_floor[id].xyz;
  const float3 normal = float3(0.f, 1.f, 0.f);
  const LightSampler light_sampler = NeeatSampler(uint2(id % 8u, id / 8u % 8u), false);
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(uint2(id, probe_seed), 1u, 9u);
  float2 sum = 0.f;
  for (uint index = 0u; index < probe_samples; ++index) {
#if defined(PATH_FIRES)
    for (uint sent = 0u; probe_ways == 1u && sent < NEEAT_RAYS; ++sent) {
      const FloorFires surface = {position, normal};
      NeeatPick pick = NeeatPickLight(light_sampler, surface, rng);
      if (pick.light == NEEAT_INVALID_LIGHT_INDEX) continue;
      pick.scatter_chance = max(normalize(pick.light_point - position).y, 0.f) / 3.14159265f;
      const NeeatPath path = {float3(1.f, 1.f, 1.f), 1.f, 1.f};
      sum.x += pick.arriving.r * NeeatWeight(light_sampler, pick, path, rng);
    }
#else
    if (probe_ways == 1u) {
      LightSample light_sample = LightSample::make();
      light_sample.LightIndex = light_sampler.SampleGlobal(NeeatRandom(rng), light_sample.SelectionPdf);
      LightCluster::MaybeUnwrap(neeat_lights, light_sample.LightIndex, light_sample.SelectionPdf, NeeatRandom(rng));
      if (light_sample.LightIndex >= neeat_control[0].AnalyticLightCount) {
        float3 place;
        const float3 arriving = FireArriving(light_sample.LightIndex, position, float2(NeeatRandom(rng), NeeatRandom(rng)), FireDiffuseScale(), place, light_sample.SolidAnglePdf)
                                * saturate(dot(normal, normalize(place - position)));
        light_sample.LightSampleableByBSDF = true;
        const float scatter_chance = max(normalize(place - position).y, 0.f) / 3.14159265f;
        if (any(arriving > 0.f)) {
          sum.x += arriving.r / light_sample.SelectionPdf
                   * light_sampler.ComputeLightVsBSDF_MIS_ForLight(position, light_sample, light_sample.SelectionPdf, 0.f, 1.f, 1.f, NEEAT_CANDIDATES, NEEAT_RAYS, scatter_chance);
        }
      }
    }
#endif
    const float high = NeeatRandom(rng);
    const float angle = 6.2831853f * NeeatRandom(rng);
    const float3 direction = float3(sqrt(high) * cos(angle), sqrt(1.f - high), sqrt(high) * sin(angle));
    float nearest = 1e30f;
    uint met = 0u;
    uint met_slot = 0u;
    bool front = false;
    float2 uv = 0.f;
    for (uint number = 0u; number < probe_triangles * probe_slots; ++number) {
      const FireSlot slot = FireSlotAt(number / probe_triangles);
      float3 places[3];
      float2 uvs[3];
      for (uint corner = 0u; corner < 3u; ++corner) {
        const FireCorner at = FireCornerAt(slot, number % probe_triangles, corner);
        const float4 place = float4(at.place, 1.f);
        places[corner] = float3(dot(slot.rows[0], place), dot(slot.rows[1], place), dot(slot.rows[2], place));
        uvs[corner] = at.uv;
      }
      const float3 edge1 = places[1] - places[0];
      const float3 edge2 = places[2] - places[0];
      const float3 face = cross(edge1, edge2);
      const float along = dot(places[0] - position, face) / dot(direction, face);
      const float3 from_corner = position + direction * along - places[0];
      const float second = dot(cross(from_corner, edge2), face) / dot(face, face);
      const float third = dot(cross(edge1, from_corner), face) / dot(face, face);
      if (!(along > 1e-4f && along < nearest && second >= 0.f && third >= 0.f && second + third <= 1.f)) continue;
      nearest = along;
      met = number % probe_triangles;
      met_slot = number / probe_triangles;
      front = dot(direction, face) < 0.f;
      uv = uvs[0] * (1.f - second - third) + uvs[1] * second + uvs[2] * third;
    }
    if (!front) continue;
    const FireRay ray = {position, position + direction * nearest, (probe_ways != 0u) ? direction.y / 3.14159265f : 0.f, float3(1.f, 1.f, 1.f), 1.f};
    const FireSlot slot = FireSlotAt(met_slot);
#if PROBE_FAULT == PROBE_MESH_ENTRY
    met_slot = 0u;  // as the mesh's record would say for all its placements
#endif
    const uint4 entry = probe_entries[met_slot];
    sum.y += FireMet(light_sampler, entry.x, FireUnpackScale(uint2(entry.y, entry.z & 0xFFFFu)), met, FireWeight(slot.form, FireRead(slot, uv, 0.f, 0.f, 0.f)), ray, rng).r;
  }
  probe_light[id] = float4(sum / (float)probe_samples, 0.f, 0.f);
}

// The mean weight of the first slot's triangle `id`.
[numthreads(64, 1, 1)]
void Glow(uint id : SV_DispatchThreadID) {
  if (id >= probe_triangles) return;
  const FireSlot slot = FireSlotAt(0u);
  const float2 uvs[3] = {FireCornerAt(slot, id, 0u).uv, FireCornerAt(slot, id, 1u).uv, FireCornerAt(slot, id, 2u).uv};
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(uint2(id, probe_seed), 1u, 11u);
  float sum = 0.f;
  for (uint index = 0u; index < probe_samples; ++index) {
    float2 at = float2(NeeatRandom(rng), NeeatRandom(rng));
    if (at.x + at.y > 1.f) at = 1.f - at;
    sum += FireWeight(slot.form, FireRead(slot, uvs[0] + (uvs[1] - uvs[0]) * at.x + (uvs[2] - uvs[0]) * at.y, 0.f, 0.f, probe_time));
  }
  probe_light[id] = float4(sum / (float)probe_samples, 0.f, 0.f, 0.f);
}

struct WeighPoint {
  float2 uv;
  float burn;
  float time;
  uint form;
};
StructuredBuffer<WeighPoint> weigh_points : register(t2);
RWStructuredBuffer<float> weigh_weights : register(u1);

[numthreads(64, 1, 1)]
void Weigh(uint id : SV_DispatchThreadID) {
  if (id >= probe_count) return;
  const WeighPoint at = weigh_points[id];
  FireSlot slot = (FireSlot)0;
  slot.form = at.form;
  slot.burn = at.burn;
  slot.maps = 2u;  // tests.cpp's set for it
  weigh_weights[id] = FireWeight(at.form, FireRead(slot, at.uv, 0.f, 0.f, at.time));
}
