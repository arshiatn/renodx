/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A path's two ways to a fire's triangle (rt_fire_lights.hlsl), weighed against each other as RTXPT does (cited: NEE =
// PathTracerNEE.hlsli, HIT = PathTracerHandleHit.hlsli, LS = LightSampler.hlsli): the light sample at a hit, and the path's
// next ray that meets it. Unit: the torches' (rt_scene.hlsli LightArriving), the light a white surface sends back.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_HITS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_HITS_HLSLI_

#include "./rt_fire_weight.hlsli"
#include "./rt_neeat.hlsli"

#if defined(PATH_FIRES)
StructuredBuffer<float2> fire_torch_shares : register(t1, space3);  // x: the part of each torch's light that burning walls give instead. Read in a frame with fires alone
// The vertex whose light is asked: whether it takes the walls' (the caller's word: a vertex of a path whose next ray takes the glow it meets).
static bool fires_taken = false;
static float fires_reach = 0.f;  // how far that next ray goes; 0: none follows
static bool path_after_mirror = false;  // the path's first ray left a mirror, whose lamps no light sample could give
#endif

// The part of the way to FireArriving's `place` that its shadow ray goes, so that it does not end on the fire's own wall
// [NV: NEE:173-188].
static const float FIRE_SHADOW_RAY = 0.9985f;

// What triangle `light` sends to `position` from the point of it that `random` picks, unshadowed and without the surface's own cosine:
// its radiance / (pi x the point's chance over solid angle) [NV: NEE:119-160]. `diffuse_scale`: the game's, which the list leaves out
// (rt_fire_lights.hlsl FIRE_WRITE). For a path hit's LightAt; a torch gives 1 - fire_torch_shares' x of its light there.
float3 FireArriving(uint light, float3 position, float2 random, float diffuse_scale, out float3 place, out float solid_chance) {
  const PolymorphicLightSample light_sample = TriangleLight::Create(PolymorphicLightInfoFull::make(neeat_lights[light])).CalcSample(random, position);
  place = light_sample.Position;
  solid_chance = light_sample.SolidAnglePdf;
  if (!(solid_chance > 0.f)) return 0.f;
  return light_sample.Radiance * (diffuse_scale / (3.14159265f * solid_chance));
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

// What a ray that meets a burning triangle's front brings, times ray.throughput by the caller [NV: HIT:296-332]. `first_light` and
// `scale` (FireUnpackScale): the hit placement's; NEEAT_INVALID_LIGHT_INDEX: it gives none. `weight`: FireWeight at the hit, from the level
// the list's mean is taken from, whatever the ray's cone. `light_sampler`: the one the light sample at ray.from had, its near_screen
// included, else the two weights do not add up to 1. Votes for the triangle [NV: HIT:324-328], then the firefly filter [NV:
// HIT:344-352].
float3 FireMet(LightSampler light_sampler, uint first_light, float3 scale, uint triangle_index, float weight, FireRay ray, inout RTXDI_RandomSamplerState rng) {
  if (first_light == NEEAT_INVALID_LIGHT_INDEX || !(weight > 0.f)) return 0.f;
  float3 light = scale * weight;
  if (ray.scatter_chance > 0.f) {
    const uint triangle_light = first_light + triangle_index;
    float by_ray;
#if defined(PATH_FIRES)
    if (neeat_fires_approximate) {
      by_ray = light_sampler.ComputeLightVsBSDF_MIS_ForBSDF_Approx(ray.scatter_chance, NEEAT_CANDIDATES, NEEAT_RAYS);
    } else
#endif
    {
      by_ray = light_sampler.ComputeBSDFMISForEmissiveTriangle(triangle_light, ray.scatter_chance, ray.from, ray.hit, NEEAT_CANDIDATES, NEEAT_RAYS);
    }
    light_sampler.InsertFeedbackFromBSDF(triangle_light, NeeatNvidiaLuminance(ray.throughput * light), by_ray, NeeatRandom(rng));
    NEEAT_VOTE_KEPT;
    light *= by_ray;
  }
  return (neeat_firefly != 0.f) ? FireflyFilter(light, neeat_firefly, ray.firefly_k) : light;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_HITS_HLSLI_
