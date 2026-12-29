/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a ray's hit takes for a blended leaf or blade (dlaa_helper/rt_material.hlsli layer_alpha, layer_left, MaterialBladeLeft; rt_see_through.hlsl
// LayerThere), as a pixel shader behind the game's own vertices (tests.cpp, cell hits). -E leaf, -E grass; -D SEE_THROUGH.
#define MATERIAL_INPUTS TestInputs

SamplerState colour_sampler : register(s0);
SamplerState burnt_sampler : register(s1);
SamplerState noise_sampler : register(s2);
Texture2D<float4> colour_map : register(t0);
Texture2D<float4> burnt_map : register(t1);
Texture2D<float4> noise_map : register(t3);
cbuffer camera_VS_PS : register(b0) {
  float3 camera_position : packoffset(c0);
}
static const float HIT_LEVEL = 1.f;  // tests.cpp binds the game that level alone

struct TestInputs {
  float4 Sample(uint map, float3 place, float unit_level);
  float4 BlendScale(uint index) { return 1.f; }
  float4 BlendConstant(uint index) { return 0.f; }
  float ShroudSight(float2 uv) { return 1.f; }
};
#include "rt_material.hlsli"

float4 TestInputs::Sample(uint map, float3 place, float unit_level) {
  if (map == MATERIAL_MAP_DIFFUSE) return colour_map.SampleLevel(colour_sampler, place.xy, unit_level);
  if (map == MATERIAL_MAP_BURNT) return burnt_map.SampleLevel(burnt_sampler, place.xy, unit_level);
  if (map == MATERIAL_MAP_DISSOLVE) return noise_map.SampleLevel(noise_sampler, place.xy, unit_level);
  return 0.f;
}

struct Layer {
  float2 motion : SV_Target0;
  float2 alpha : SV_Target1;
};
Layer LayerOf(MaterialDecoded decoded, float edge) {
  if (decoded.layer_alpha < 1.f / 255.f || decoded.layer_left < 0.f || edge < 0.f) discard;
  Layer layer;
  layer.motion = float2(3.f, -2.f);  // the cell's own: not what it asks
  layer.alpha = float2(saturate(decoded.layer_alpha), 1.f);
  return layer;
}
MaterialPoint PointOf(float2 uv, float4 instance_words) {
  MaterialPoint hit = (MaterialPoint)0;
  hit.uv.xy = uv;
  hit.normal = float3(0.f, 1.f, 0.f);
  hit.across = float3(1.f, 0.f, 0.f);
  hit.along = float3(0.f, 0.f, 1.f);
  hit.level = hit.leaf_level = HIT_LEVEL;
  hit.instance[0] = instance_words;
  return hit;
}

Layer leaf(float4 position : SV_Position, float4 world : TEXCOORD0, float3 uv_tint : TEXCOORD1, float burn : TEXCOORD5, float4 normal_fade : TEXCOORD2) {
  TestInputs inputs;
  return LayerOf(MaterialDecodeTree(inputs, MATERIAL_KIND_LEAF | MATERIAL_CUTS, (MaterialDraw)0, (MaterialFrame)0, PointOf(uv_tint.xy, float4(0.f, normal_fade.w, burn, 0.f))), 0.f);
}

Layer grass(float4 position : SV_Position, float4 unused : COLOR0, float4 world : TEXCOORD0, float2 uv : TEXCOORD1, float2 burn : TEXCOORD6) {
  TestInputs inputs;
  const MaterialPoint hit = PointOf(uv, float4(burn.y, 0.f, 0.f, 0.f));
  const float3 face = normalize(cross(ddx_coarse(world.xyz), ddy_coarse(world.xyz)));
  return LayerOf(MaterialDecodeGrass(inputs, MATERIAL_KIND_GRASS | MATERIAL_CUTS, (MaterialDraw)0, (MaterialFrame)0, hit), MaterialBladeLeft(inputs, hit, face, normalize(world.xyz - camera_position)));
}
