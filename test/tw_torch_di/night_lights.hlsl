/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp NightLights: the light of a recorded night frame's own torches (night_lights.py) at its sampled pixels, each light
// taken as the frame takes it: the DI pixels' listed lights by the helper's DI, every light by the game's draw times the
// add-on's own visibility (rt_local_lights.hlsli). Per record: all lights' light, DI's part, the draws' part (diffuse,
// without shadows).
#include "../../src/games/twattila/rt_local_lights.hlsli"

struct Light {
  float4 light;  // place, reach
  float brightness;
  int listed;  // its place in the frame's list; -1: not listed
  float channel;
  float traced_reach;  // its reach in the list, a few frames older; 0: as drawn
};
struct Record {
  uint4 list[2];  // its tile's list, a byte a slot
  float3 position;
  uint di;  // a DI pixel
  float3 normal;
  uint word;  // the mask's
};
StructuredBuffer<Light> lights : register(t0);
StructuredBuffer<Record> records : register(t1);
RWStructuredBuffer<float4> sums : register(u0);

[numthreads(16, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint count, light_count, stride;
  records.GetDimensions(count, stride);
  lights.GetDimensions(light_count, stride);
  if (id.x >= count) return;
  const Record record = records[id.x];
  const int2 pixel = int2(id.x % 480u, id.x / 480u) * 8;  // a tile a record
  float3 sum = 0.f;
  [loop]
  for (uint index = 0u; index < light_count; ++index) {
    const Light light = lights[index];
    const float3 to_light = light.light.xyz - record.position;
    const float reached = length(to_light);
    const float2 falloff = max(1.f - (reached / float2(light.light.w, light.traced_reach > 0.f ? light.traced_reach : light.light.w)), 0.f);
    if (all(falloff == 0.f)) continue;
    // By its draw and by the list.
    const float2 lit = light.brightness * falloff * falloff * max(dot(to_light, record.normal) / max(reached, 1e-9f), 0.f);
    bool in_tile = false;
    [loop]
    for (uint slot = 0u; slot < 32u; ++slot) {
      if (int((record.list[slot >> 4][(slot >> 2) & 3u] >> ((slot & 3u) * 8u)) & 0xFFu) == light.listed) in_tile = true;
    }
    sum += float3(lit.x, (record.di != 0u && in_tile) ? lit.y : 0.f, lit.x * RtLocalLightVisibility(pixel, light.light));
  }
  sums[id.x] = float4(sum, 0.f);
}
