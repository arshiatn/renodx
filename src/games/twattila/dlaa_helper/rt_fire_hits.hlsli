/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A path's two ways to a fire's triangle (rt_fire_lights.cs_6_5.hlsl), weighed against each other as RTXPT does (cited: NEE =
// PathTracerNEE.hlsli, HIT = PathTracerHandleHit.hlsli, LS = LightSampler.hlsli): the light sample at a hit, and the path's
// next ray that meets it. Unit: the torches' (rt_scene.hlsli LightArriving), the light a white surface sends back.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_HITS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_HITS_HLSLI_

#include "./rt_fire_weight.hlsli"
#include "./rt_neeat.hlsli"

// The part of the way to FireArriving's `place` that its shadow ray goes, so that it does not end on the fire's own wall
// [NV: NEE:173-188]. Not the torches' 0.5 m, which would let light through thin walls.
static const float FIRE_SHADOW_RAY = 0.9985f;

// What triangle `light` gives a surface unshadowed: a point on it, its radiance x N.L / (pi x the point's chance over solid
// angle) [NV: NEE:119-160]. For a path hit's LightAt; a torch gives (1 - FireShare(its area)) of its light there.
float3 FireArriving(uint light, float3 position, float3 normal, inout RTXDI_RandomSamplerState rng, out float3 place, out float solid_chance) {
  const float2 random = float2(NeeatRandom(rng), NeeatRandom(rng));
  const PolymorphicLightSample light_sample = TriangleLight::Create(PolymorphicLightInfoFull::make(neeat_lights[light])).CalcSample(random, position);
  place = light_sample.Position;
  solid_chance = light_sample.SolidAnglePdf;
  if (!(solid_chance > 0.f)) return 0.f;
  return light_sample.Radiance * (saturate(dot(normal, normalize(place - position))) / (3.14159265f * solid_chance));
}

// The path's ray that met the triangle.
struct FireRay {
  float3 from;            // where it left
  float3 hit;
  float scatter_chance;   // its own chance over solid angle, as the light sample at `from` had it (NeeatPath); 0: no light
                          // sample there could give this light (a mirror, a ray through a leaf): then all of it counts
  float3 throughput;      // the path's, up to this hit
  float firefly_k;        // the path's, with this ray in it
};

// What a ray that meets a burning triangle's front brings, times ray.throughput by the caller [NV: HIT:296-332]. `entry`: the
// hit instance's patch (fire_entries); `weight`: FireWeight of FireRead at the hit with a footprint of 0, the level the list's
// mean is taken from, whatever the ray's cone. `light_sampler`: the one the light sample at ray.from had, its near_screen
// included, else the two weights do not add up to 1. Votes for the triangle [NV: HIT:324-328], then the firefly filter [NV:
// HIT:344-352].
float3 FireMet(LightSampler light_sampler, uint4 entry, uint triangle_index, float weight, FireRay ray, inout RTXDI_RandomSamplerState rng) {
  if (entry.x == NEEAT_INVALID_LIGHT_INDEX || !(weight > 0.f)) return 0.f;
  float3 light = FireUnpackScale(uint2(entry.y, entry.z & 0xFFFFu)) * weight;
  if (ray.scatter_chance > 0.f) {
    const uint triangle_light = entry.x + triangle_index;
    const float by_ray = light_sampler.ComputeBSDFMISForEmissiveTriangle(triangle_light, ray.scatter_chance, ray.from, ray.hit, NEEAT_CANDIDATES, NEEAT_RAYS);
    light_sampler.InsertFeedbackFromBSDF(triangle_light, NeeatNvidiaLuminance(ray.throughput * light), by_ray, NeeatRandom(rng));
    light *= by_ray;
  }
  return (neeat_firefly_threshold != 0.f) ? FireflyFilter(light, neeat_firefly_threshold, ray.firefly_k) : light;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_HITS_HLSLI_
