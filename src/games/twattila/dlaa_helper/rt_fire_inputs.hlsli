/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the fire passes (rt_fire_lights.hlsl) read the frame: its placements, their triangles and maps, its torches.
// Plain buffers so far, which test/tw_rt_fire fills; the wiring replaces the accessors' bodies with the helper's own data.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_INPUTS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_INPUTS_HLSLI_

#include "../torch_falloff.hlsli"
#include "./rt_fire_weight.hlsli"

static const uint FIRE_NO_KEY = 0xFFFFFFFFu;

// A placement: one instance of the ray tracing scene.
struct FireSlot {
  // The TLAS instance's: from where the mesh's ray structure has its corners (a still mesh's first placement in the world) to
  // this placement in the world.
  float4 rows[3];
  // The game's own, from the mesh's space to this placement: rows x the first placement's (rt_place build_rows). The box is in
  // that space; one around the structure's corners would be the turned first placement's world box, metres too wide.
  float4 box_rows[3];
  float3 box_low;
  uint triangles;
  float3 box_high;
  uint first_corner;
  uint form;  // FIRE_NONE also for what no path ray can meet: grass, sprites, smoke
  float burn;
  uint maps;
  uint key;  // its place in the table of kept placements; FIRE_NO_KEY: none, so no votes carry over
};

// A torch of the game's list, in the order of the light list.
struct FireTorch {
  float3 place;
  float reach;
  float3 colour;  // at the game's diffuse scale (rt_scene.hlsli LightArriving)
  uint kind;  // dlaa_bridge.h RtLight::kind
};
static const uint LIGHT_LINEAR = 1u;  // rt_scene.hlsli's

struct FireCorner {
  float3 place;  // as the ray structure has it
  float2 uv;
};

static const uint FIRE_MAP_SETS = 4u;

StructuredBuffer<FireSlot> fire_slots : register(t0, space3);
StructuredBuffer<FireTorch> fire_torches : register(t1, space3);
StructuredBuffer<FireCorner> fire_corners : register(t2, space3);
StructuredBuffer<float> fire_diffuse_scales : register(t3, space3);
Texture2D<float4> fire_maps[FIRE_MAP_SETS] : register(t4, space3);
Texture2D<float4> fire_colour_maps[FIRE_MAP_SETS] : register(t8, space3);
Texture2D<float4> fire_burnt_maps[FIRE_MAP_SETS] : register(t12, space3);
SamplerState fire_sampler : register(s0, space3);

FireSlot FireSlotAt(uint slot) { return fire_slots[slot]; }

FireTorch FireTorchAt(uint torch) { return fire_torches[torch]; }

// The game's diffuse scale: 0.004 with its HDR on, else 1; 0 is not known yet.
float FireDiffuseScale() { return (fire_diffuse_scales[0] > 0.f) ? fire_diffuse_scales[0] : 1.f; }

FireCorner FireCornerAt(FireSlot slot, uint triangle_index, uint corner) {
  return fire_corners[slot.first_corner + triangle_index * 3u + corner];
}

// The texels of a placement's colour map (xy) and fire map (zw), finest level.
float4 FireTexels(FireSlot slot) {
  uint2 colour;
  uint2 fire;
  fire_colour_maps[NonUniformResourceIndex(slot.maps)].GetDimensions(colour.x, colour.y);
  fire_maps[NonUniformResourceIndex(slot.maps)].GetDimensions(fire.x, fire.y);
  return float4(colour, fire);
}

// The formula's inputs at `uv`, or their means over a footprint (`across`, `along`: SampleGrad's), one read a map and the
// fire map's two. The light list and the rays both read points (0, 0): the glow of the maps' means is not the mean glow.
FireInputs FireRead(FireSlot slot, float2 uv, float2 across, float2 along, float time) {
  const uint maps = NonUniformResourceIndex(slot.maps);
  const float2 fire_uv = FireUv(slot.form, uv);
  const float2 fire_across = FireUv(slot.form, across);
  const float2 fire_along = FireUv(slot.form, along);
  const float4 colour = fire_colour_maps[maps].SampleGrad(fire_sampler, uv, across, along);
  FireInputs inputs;
  inputs.colour = colour.rgb;
  inputs.alpha = colour.a;
  inputs.burnt = 0.f;
  if (slot.form == FIRE_BRANCH || slot.form == FIRE_LEAF) inputs.burnt = fire_burnt_maps[maps].SampleGrad(fire_sampler, uv, across, along).rgb;
  inputs.still = fire_maps[maps].SampleGrad(fire_sampler, fire_uv, fire_across, fire_along).zw;
  inputs.scroll = fire_maps[maps].SampleGrad(fire_sampler, fire_uv + float2(0.f, FIRE_SCROLL * time), fire_across, fire_along).x;
  inputs.burn = slot.burn;
  return inputs;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_INPUTS_HLSLI_
