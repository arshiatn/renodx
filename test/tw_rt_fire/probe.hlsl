/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's own shaders. Light: what NVIDIA's sampler and triangle light give an open floor from the list the fire passes
// wrote. Weigh: the fire formula at a point, for the game's own shaders beside it.
#include "../../src/games/twattila/dlaa_helper/rt_neeat.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_fire_inputs.hlsli"

#define PROBE_BOTH_SIDES 1
#define PROBE_CLUSTER_CHANCE 2

cbuffer Probe : register(b0) {
  uint probe_count;
  uint probe_samples;
  uint probe_seed;
  uint probe_twins_kept;  // a fault: a twin gives its light beside its triangles
};

StructuredBuffer<float4> probe_floor : register(t0);  // places; the normal is +y
StructuredBuffer<uint> probe_twins : register(t1);    // fire_twin_bits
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
    // The game's light (rt_scene.hlsli LightArriving), of a torch that is no twin.
    if (probe_twins_kept == 0u && (probe_twins[light / 32u] & (1u << (light % 32u))) != 0u) continue;
    const FireTorch torch = FireTorchAt(light);
    const float light_distance = length(torch.place - position);
    const float falloff = saturate(1.f - light_distance / torch.reach);
    sum.y += torch.colour.r * falloff * ((torch.falls_linearly != 0u) ? 1.f : falloff) * max(torch.place.y - position.y, 0.f) / (light_distance * chance);
  }
  probe_light[id] = float4(sum.xy / (float)probe_samples, sum.zw);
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
