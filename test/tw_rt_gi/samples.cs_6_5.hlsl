/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's paths: each bounce texel's surface and initial sample as rt_path.hlsli PathTraceTexel (GI_RTXDI) stores them,
// with light the test knows (SAMPLE_*), in place of a traced scene.
#include "../../src/games/twattila/dlaa_helper/rt_gi_bridge.hlsli"

static const uint SAMPLE_NONE = 0u;     // no sample (its weight 0)
static const uint SAMPLE_SKY = 1u;      // a cosine ray that met nothing, light 1
static const uint SAMPLE_CEILING = 2u;  // a cosine ray that met the plane at ceiling_height, light 1 (past the reach: the sky's 1)
static const uint SAMPLE_OWN = 3u;      // straight up, 100 m over the texel, light 1: its place names its texel
static const uint SAMPLE_GIVEN = 4u;    // 1000 m along given_direction, given_light, W a cosine ray's
static const uint SAMPLE_PLANT = 5u;    // SAMPLE_OWN; every second 8 x 8 group's texel (3, 5) plant_scale times as bright
static const uint SAMPLE_BROKEN = 6u;   // SAMPLE_SKY; every 16th texel's light infinite

cbuffer Samples : register(b0, space9) {
  uint sample_kind;
  float ceiling_height;  // over the ground
  float plant_scale;
  float ground_left;     // the world's x at the bounce's left edge
  float3 given_direction;
  float texel_size;      // metres
  float3 given_light;
  uint samples_padding;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  const float3 up = float3(0.f, 1.f, 0.f);
  const float3 origin = float3(ground_left + ((float)id.x + 0.5f) * texel_size, 0.f, ((float)id.y + 0.5f) * texel_size);
  surface_origins[REUSE_SET][id.xy] = float4(origin, 1.f);
  surface_normal[id.xy] = float4(up, 0.f);

  float3 direction = up;
  float sample_distance = 100.f;
  if (sample_kind == SAMPLE_SKY || sample_kind == SAMPLE_CEILING || sample_kind == SAMPLE_BROKEN) {
    direction = CosineDirection(up, Random(uint4(id.xy, frame, 1u)), Random(uint4(id.xy, frame, 2u)));
    sample_distance = GI_SKY_DISTANCE;
  } else if (sample_kind == SAMPLE_GIVEN) {
    direction = given_direction;
    sample_distance = 1000.f;
  }
  Reservoir made;
  made.light = (sample_kind == SAMPLE_GIVEN) ? given_light : 1.f;
  if (sample_kind == SAMPLE_CEILING && direction.y * FirstRange() > ceiling_height) sample_distance = ceiling_height / direction.y;
  if (sample_kind == SAMPLE_PLANT && ((id.x >> 3) & 1u) == 0u && all((id.xy & 7u) == uint2(3u, 5u))) made.light *= plant_scale;
  if (sample_kind == SAMPLE_BROKEN && all((id.xy & 15u) == 7u)) made.light = asfloat(0x7F800000u);
  made.hit = origin + direction * sample_distance;
  if (sample_kind == SAMPLE_CEILING && sample_distance < GI_SKY_DISTANCE) made.hit.y = ceiling_height;
  made.hit_normal = (sample_kind == SAMPLE_CEILING && sample_distance < GI_SKY_DISTANCE) ? -up : -direction;
  made.weight = (sample_kind == SAMPLE_NONE) ? 0.f : RTXDI_PI / max(direction.y, 1e-6f);
  made.count = 1.f;
  StoreReservoir(reuse_samples[1u - REUSE_SET], reuse_data[1u - REUSE_SET], id.xy, made, 0.f);
}
