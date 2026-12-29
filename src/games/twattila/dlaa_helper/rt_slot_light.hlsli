/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun's and the torches' light on a surface a ray met, by its material (rt_material_slot.hlsli): rt_path.hlsli's own functions, which stay
// for the surfaces the screen shows, with the slot in place of the normal, the colour and the share that goes through. A light is asked with
// its own direction as the normal, so without an angle, and takes the slot's answer to that direction where a try is weighed as where one is
// kept: one factor a pick, for either side of the surface [NV: RTXDI FullSample RtxdiApplicationBridge\RAB_LightSampling.hlsli:79-85].
// A torch of the Game's Look gives its centre's light, by the centre's direction; its shadow ray goes to a point of its sphere.
// rt_path.hlsli includes it in the builds with RT_HIT_MATERIALS alone.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SLOT_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SLOT_LIGHT_HLSLI_

#if defined(SEE_THROUGH)
static float3 layers_left = 1.f;  // what the see-through things on the last light ray's way leave of it (rt_see_through.hlsl LayerOccluded)
static bool layer_lit = false;    // the light of a surface that the camera sees: torches light it whatever the paths' hits get
#define THROUGH_LAYERS * layers_left
#define TORCHES_LIGHT_HIT (layer_lit || UnseenLocalLights())
#else
#define THROUGH_LAYERS
#define TORCHES_LIGHT_HIT UnseenLocalLights()
#endif

// The sun's light sent on `view`, from the point `disk` of its disk: one point for the angle and for the ray [NV: RTXPT
// IntroSample\IntroHitLighting.hlsli:98-111].
float3 SlotSunLight(float3 surface, float3 behind, MaterialSlot slot, float3 view, float2 disk) {
  const float4 centre = sun[uint2(0, 0)];
  if (centre.w == 0.f || light_kept[1].w <= 0.f) return 0.f;
  const float3 toward_sun = SunLightPoint(centre.xyz, disk);
#if defined(MUTANT_SLOT_SUN_CENTRE)
  const float3 light = light_kept[1].rgb * SlotValue(slot, view, centre.xyz);  // tests only: another point for the angle than for the ray
#else
  const float3 light = light_kept[1].rgb * SlotValue(slot, view, toward_sun);
#endif
  if (!any(light > 0.f) || NEE_OCCLUDED(SlotStart(slot, toward_sun, surface, behind), toward_sun, 1.0e4f, NO_GRASS_SMOKE)) return 0.f;
  return light THROUGH_LAYERS;
}

// PickLocalLight's.
LightPick PickLocalLight(float3 surface, MaterialSlot slot, float3 view, float u, out float total) {
  total = 0.f;
  LightPick pick = (LightPick)0;
  [loop]
  for (uint index = 0u; index < min(light_count, 32u); ++index) {
    const float3 toward = normalize(lights[index].xyz - surface);
    float3 direction;
    float light_distance;
    const float3 arriving = LightArriving(index, surface, toward, direction, light_distance) * SlotValue(slot, view, toward);
    const float weight = Luminance(arriving);
    if (weight <= 0.f) continue;
    total += weight;
    const float odds = weight / total;
    if (u < odds) {
      pick.index = index;
      pick.arriving = arriving;
      pick.weight = weight;
      pick.direction = direction;
      pick.light_distance = light_distance;
      u /= odds;
    } else {
      u = saturate((u - odds) / max(1.f - odds, 1e-6f));
    }
  }
  return pick;
}

#if defined(PATH_REGIR)
// What torch `index` of the whole list gives from its point `uv` (a real one's; else its centre).
float3 SlotTorch(uint index, float2 uv, float3 surface, MaterialSlot slot, float3 view, out float3 light_point, out float point_chance, out float3 direction,
                 out float light_distance) {
  const ListedLight torch = ListedLightOf(index, false);
  const bool real = (torch.kind & TORCH_REAL) != 0u;
  light_point = LightPoint(surface, torch.place.xyz, light_size, uv, real, point_chance);
  const float3 toward = normalize((real ? light_point : torch.place.xyz) - surface);
  float3 arriving;
  if (real) {
    arriving = RealListedLightArriving(torch, surface, toward, light_point, direction, light_distance);
  } else {
    arriving = ListedLightArriving(index, surface, toward, direction, light_distance);
  }
#if defined(MUTANT_SLOT_TRY_BARE)
  return arriving;  // tests only: weighed, and kept, without the slot
#else
  return arriving * SlotValue(slot, view, toward);
#endif
}

// PickTorchLight's.
LightPick PickTorchLight(RTXDI_LocalLightSelectionContext cell, float3 surface, MaterialSlot slot, float3 view, inout RTXDI_RandomSamplerState rng,
                         inout RTXDI_RandomSamplerState point_rng) {
  RTXDI_DIReservoir kept = RTXDI_EmptyDIReservoir();
  LightPick pick = (LightPick)0;
  [loop]
  for (uint candidate = 0u; candidate < TORCH_CANDIDATES; ++candidate) {
    RAB_LightInfo light;
    uint index;
    float weight;
    RTXDI_SelectNextLocalLight(cell, RTXDI_GetNextRandom(rng), light, index, weight);
    float3 direction = 0.f;  // as in PickTorchLight: dxc carries what is left unset round the loop (R-1952)
    float light_distance = 0.f;
    float3 arriving = 0.f;
    RTXDI_SampledLightData at = RTXDI_SampledLightData_CreateInvalidData();
    if (weight > 0.f) {
      if ((ListedLightOf(index, false).kind & TORCH_REAL) != 0u) at.uvData = TorchPointWord(point_rng);
      float3 light_point;
      float chance;
      arriving = SlotTorch(index, RTXDI_SampledLightData_GetUVDataFloat2(at), surface, slot, view, light_point, chance, direction, light_distance);
    }
    if (RTXDI_StreamSample(kept, index, 0.f, RTXDI_GetNextRandom(rng), Luminance(arriving), weight / (float)TORCH_CANDIDATES)) {
      pick.index = index;
      pick.uv = at.uvData;
      pick.arriving = arriving;
      pick.direction = direction;
      pick.light_distance = light_distance;
    }
  }
  RTXDI_FinalizeResampling(kept, 1.f, 1.f);
  pick.weight = kept.weightSum;
  return pick;
}
#endif

// HitTorchLight's: in SHaRC's builds the ray goes to a point of the torch's sphere, in the others TorchLight's, its centre.
float3 HitTorchLight(float3 surface, float3 behind, MaterialSlot slot, float3 view, uint4 seed) {
#if defined(SHARC) && SHARC_UPDATE
  const uint picks = 1u;
#else
  const uint picks = TORCH_REGIR ? 1u : LOCAL_LIGHT_PICKS;
#endif
  float3 sum = 0.f;
  [loop]
  for (uint number = 0u; number < picks; ++number) {
    const uint4 own_seed = seed + uint4(0u, 0u, 0u, number);
    LightPick pick;
    float weight;
    bool real;
#if defined(SHARC)
    float3 place;
#endif
#if defined(PATH_REGIR)
    if (TORCH_REGIR) {
      RTXDI_RandomSamplerState rng = RabSampler(own_seed + uint4(0u, 0u, 0u, TORCH_KIND_SHIFT));
      const RAB_Surface at = {surface, slot.normal};
      const RTXDI_LocalLightSelectionContext cell =
          RTXDI_InitializeLocalLightSelectionContextReGIRRIS(rng, RegirLights(), RegirLightTiles(), regir, at);
      RTXDI_RandomSamplerState point_rng = RabSampler(own_seed + uint4(0u, 0u, 0u, LIGHT_POINT_KIND_SHIFT));
      pick = PickTorchLight(cell, surface, slot, view, rng, point_rng);
      weight = pick.weight;
      const ListedLight torch = ListedLightOf(pick.index, false);
      real = (torch.kind & TORCH_REAL) != 0u;
#if defined(SHARC)
      place = torch.place.xyz;
#endif
    } else
#endif
    {
      float total;
      pick = PickLocalLight(surface, slot, view, Random(own_seed), total);
      weight = total / max(pick.weight, 1e-30f);
      real = LightReal(pick.index);
#if defined(SHARC)
      place = lights[pick.index].xyz;
#endif
    }
    if (pick.weight <= 0.f) continue;
#if defined(SHARC)
    if (!real) {
      float chance;
      const float2 random = float2(Random(own_seed + uint4(0u, 0u, 0u, LIGHT_POINT_KIND_SHIFT)),
                                   Random(own_seed + uint4(0u, 0u, 0u, LIGHT_POINT_KIND_SHIFT + TORCH_KIND_SHIFT)));
      const float3 to_point = LightPoint(surface, place, light_size, random, false, chance) - surface;
      pick.light_distance = length(to_point);
      pick.direction = to_point / pick.light_distance;
    }
#endif
    if (LightReaches(SlotStart(slot, pick.direction, surface, behind), pick.direction, pick.light_distance)) {
#if defined(MUTANT_SLOT_TORCH_NO_FOG)
      sum += pick.arriving * weight;  // tests only: the torch shines through the fog
#else
      sum += pick.arriving * weight * TorchFogLeft(real, surface + pick.direction * pick.light_distance, surface) THROUGH_LAYERS;
#endif
    }
  }
  return sum / picks;
}

#if defined(PATH_NEEAT)
// NeeatTorchLight's: the slot is in the light that arrives, so the votes and the filter see it there; what the path multiplies it by is 1.
struct SlotTorches {
  float3 position;
  MaterialSlot slot;
  float3 view;
#if defined(NEEAT_LIGHT_TREE)
  float3 TreeNormal() {  // by the kind: a leaf's `through` is 0 and light comes through it all the same
#if !defined(MUTANT_TREE_LEAF_SIDE)  // tests only: a leaf loses the torches behind it
    if (slot.kind != SLOT_SOLID) return 0.f;
#endif
    return slot.normal;
  }
#endif
  float3 LightAt(uint light, float2 random, out float3 light_point, out float point_chance) {
    light_point = 0.f;
    point_chance = 1.f;
#if defined(PATH_FIRES)
    if (light >= listed_lights) {
      if (!fires_taken) return 0.f;
      const float3 arriving = FireArriving(light, position, random, FireDiffuseScale(), light_point, point_chance);
      return any(arriving > 0.f) ? (arriving * SlotValue(slot, view, normalize(light_point - position))) : 0.f;
    }
    const float kept = fires_taken ? (1.f - fire_torch_shares[light].x) : 1.f;
#else
    if (light >= listed_lights) return 0.f;
#endif
    float3 direction;
    float light_distance;
#if defined(PATH_FIRES)
    return kept * SlotTorch(light, random, position, slot, view, light_point, point_chance, direction, light_distance);
#else
    return SlotTorch(light, random, position, slot, view, light_point, point_chance, direction, light_distance);
#endif
  }
};
float3 NeeatTorchLight(float3 surface, float3 behind, MaterialSlot slot, float3 view, uint4 seed) {
  RTXDI_RandomSamplerState rng = RabSampler(seed + uint4(0u, 0u, 0u, TORCH_KIND_SHIFT));
  const SlotTorches torches = {surface, slot, view};
  const LightSampler light_sampler =
      NeeatSampler(path_place.pixel, LightSampler::IsScreenSpaceCoherentHeuristic(neeat_control, path_place.cone.width, path_place.cone.travelled));
  const NeeatPath path = {float3(1.f, 1.f, 1.f), Average(path_place.colour * path_place.throughput), path_place.cone.firefly_k};
  float3 light = 0.f;
  [loop]
  for (uint ray = 0u; ray < NEEAT_RAYS; ++ray) {
    NeeatPick pick = NeeatPickLight(light_sampler, torches, rng);
    if (pick.light == NEEAT_INVALID_LIGHT_INDEX) continue;
    const float3 to_light = pick.light_point - surface;
    const float light_distance = length(to_light);
    const float3 direction = to_light / max(light_distance, 1e-6f);
#if defined(PATH_FIRES)
    const bool fire = pick.light >= listed_lights;
    if (fire && light_distance <= fires_reach) pick.scatter_chance = SlotDensity(slot, view, direction);
    if (!LightReaches(SlotStart(slot, direction, surface, behind), direction, light_distance * (fire ? FIRE_SHADOW_RAY : 1.f))) continue;
#else
    const bool fire = false;
    if (!LightReaches(SlotStart(slot, direction, surface, behind), direction, light_distance)) continue;
#endif
#if !defined(MUTANT_SLOT_NEEAT_NO_FOG)
    // A burning wall's light has the haze that the path's own ray to it meets, as a real torch's.
    pick.arriving *= TorchFogLeft(fire || (ListedLightOf(pick.light, false).kind & TORCH_REAL) != 0u, pick.light_point, surface);
#endif
    light += pick.arriving * NeeatWeight(light_sampler, pick, path, rng) THROUGH_LAYERS;
  }
  return light;
}
#endif

// UnseenLight's: the light the hit sends on `view` of the sun and, where UnseenLocalLights, of the torches.
float3 UnseenLight(float3 surface, float3 behind, MaterialSlot slot, float3 view, uint4 light_seed) {
  float3 emitted = SlotSunLight(surface, behind, slot, view, HitSunDisk(light_seed));
#if defined(PATH_FIREFLY)
  emitted *= FireflyShare(emitted, ComputeNewScatterFireflyFilterK((lpfloat)path_place.cone.firefly_k, 1e30f, 1.f));  // as HitSunLight
#endif
  if (TORCHES_LIGHT_HIT) {
#if defined(PATH_NEEAT)
    emitted += NeeatTorchLight(surface, behind, slot, view, light_seed);
#else
    emitted += TorchLightSent(HitTorchLight(surface, behind, slot, view, light_seed));
#endif
  }
  return emitted;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SLOT_LIGHT_HLSLI_
