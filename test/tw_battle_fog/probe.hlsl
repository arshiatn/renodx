/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's compute passes: the shipped rt_battle_fog.hlsli and rt_leg_fog.hlsli at the test's points. ThroughFog is the
// helper's (dlaa_helper/rt_path.hlsli) with the battle fog's branch, its flag taken as set.
#include "rt_battle_fog.hlsli"
#include "rt_leg_fog.hlsli"

struct Place {
  float3 camera;
  uint set;
  float3 origin;
  float light_scale;
  float3 hit;
  float unused;
  float4 light;
};

StructuredBuffer<Place> places : register(t0);
Texture2D<float4> sun_rows : register(t1);  // a set's sun texture a row
TextureCubeArray<float3> fog_sky : register(t34);
SamplerState alpha_sampler : register(s0);
RWStructuredBuffer<float4> results : register(u0);

float3 ThroughLegFog(uint set, float3 light_there, float3 camera, float3 origin, float3 hit) {
  float4 texels[5];
  [unroll]
  for (uint texel = 0u; texel < 5u; ++texel) texels[texel] = sun_rows[uint2(LEG_FOG_TEXEL + texel, set)];
  const LegFog fog = LegFogOf(texels);
  if (fog.set == 0.f) return light_there;
  const float3 left = LegFogLeft(fog, origin, hit, distance(origin, camera));
  return light_there * left + fog.source * (1.f - left);
}

float3 ThroughFog(uint set, float3 light_there, float3 camera, float3 origin, float3 hit) {
  const float4 battle = sun_rows[uint2(BATTLE_FOG_TEXEL + 2u, set)];
  if (battle.w == BATTLE_FOG_MARK) {
    const float4 way = BattleFogOnWay(sun_rows[uint2(BATTLE_FOG_TEXEL, set)], sun_rows[uint2(BATTLE_FOG_TEXEL + 1u, set)], battle,
                                      camera, origin, hit, fog_sky, alpha_sampler);
    return light_there * way.w + way.rgb;
  }
  return ThroughLegFog(set, light_there, camera, origin, hit);
}

[numthreads(64, 1, 1)]
void through_fog(uint3 id : SV_DispatchThreadID) {
  const Place place = places[id.x];
  results[id.x] = float4(ThroughFog(place.set, place.light.rgb * place.light_scale, place.camera, place.origin, place.hit), 1.f);
}

// A helper before the battle fog's branch.
[numthreads(64, 1, 1)]
void through_leg_fog(uint3 id : SV_DispatchThreadID) {
  const Place place = places[id.x];
  results[id.x] = float4(ThroughLegFog(place.set, place.light.rgb * place.light_scale, place.camera, place.origin, place.hit), 1.f);
}
