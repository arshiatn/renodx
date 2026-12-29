/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's paths: each bounce texel's surface and initial sample as rt_path.hlsli PathTraceTexel (GI_RTXDI) stores them,
// with light the test knows (SAMPLE_*), in place of a traced scene. The sky's light as the paths store it, before the receiver's
// SkyCalibration: "light 1" is 1 once it arrived at a level surface.
#include "../../src/games/twattila/dlaa_helper/rt_gi_bridge.hlsli"

static const uint SAMPLE_NONE = 0u;     // no sample (its weight 0)
static const uint SAMPLE_SKY = 1u;      // a cosine ray that met nothing, light 1
static const uint SAMPLE_CEILING = 2u;  // a cosine ray that met the plane at ceiling_height, light 1 (past the reach: the sky's 1)
static const uint SAMPLE_OWN = 3u;      // straight up, 100 m over the texel, light 1: its place names its texel
static const uint SAMPLE_GIVEN = 4u;    // 1000 m along given_direction, given_light, W a cosine ray's
static const uint SAMPLE_PLANT = 5u;    // SAMPLE_OWN; every second 8 x 8 group's texel (3, 5) plant_scale times as bright
static const uint SAMPLE_BROKEN = 6u;   // SAMPLE_SKY; every 16th texel's light infinite
static const uint SAMPLE_STRIPS = 7u;   // SAMPLE_CEILING in strips 2 m wide (in x) of two colours, no light past the reach
static const uint SAMPLE_FACES = 8u;    // the ambient cube's sky (SkyLight); the left half faces given_direction, the right half given_light
static const uint SAMPLE_PLATE = 9u;    // SAMPLE_SKY under a black plate at ceiling_height over x < plate_end, for plate_share of the rays
static const uint SAMPLE_NEAR = 10u;    // given_direction (metres) from the texel, facing down, light 1, W a cosine ray's

// Two colours RTXDI's reservoirs keep as they are (Utils\Color.hlsli RTXDI_EncodeRGBToLogLuv's 14 and 9 bits: another one moves by up
// to 3 % a channel).
static const float3 STRIP_LIGHTS[2] = {{1.00094f, 0.09928f, 0.0514f}, {0.02002f, 0.10004f, 0.59942f}};

cbuffer Samples : register(b0, space9) {
  uint sample_kind;
  float ceiling_height;  // over the ground
  float plant_scale;
  float ground_left;     // the world's x at the bounce's left edge
  float3 given_direction;
  float texel_size;      // metres
  float3 given_light;
  float ground_top;      // the world's z at the bounce's top edge
  float ground_height;   // the world's y
  float view_distance;   // from the camera down to it (POSITIONS)
  float plate_end;
  uint plate_share;  // of 255, as an instance's word (rt_fade_word.hlsli)
};

#if defined(POSITIONS)
// The host's positions of the same ground, by render pixel (texel_size a pixel's here).
RWTexture2D<float4> made_positions : register(u0, space9);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  made_positions[id.xy] = float4(ground_left + ((float)id.x + 0.5f) * texel_size, ground_height, ground_top + ((float)id.y + 0.5f) * texel_size, view_distance);
}
#else
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  fade_pixel = id.xy;
  const bool faces = sample_kind == SAMPLE_FACES;
  const float3 up = faces ? ((id.x < bounce_width / 2u) ? given_direction : given_light) : float3(0.f, 1.f, 0.f);
  float3 origin = float3(ground_left + ((float)id.x + 0.5f) * texel_size, ground_height, ground_top + ((float)id.y + 0.5f) * texel_size);
  if (PlacesFromEye()) origin = BounceOrigin(float4(origin, view_distance), up, true, view_projection[1], view_projection[3]);  // else on the ground itself
  surface_origins[REUSE_SET][id.xy] = float4(origin, 1.f);
  surface_normal[id.xy] = float4(up, 0.f);

  float3 direction = up;
  float sample_distance = 100.f;
  const bool ceiling = sample_kind == SAMPLE_CEILING || sample_kind == SAMPLE_STRIPS;
  if (sample_kind == SAMPLE_SKY || ceiling || sample_kind == SAMPLE_BROKEN || faces || sample_kind == SAMPLE_PLATE) {
    direction = CosineDirection(up, Random(uint4(id.xy, frame, 1u)), Random(uint4(id.xy, frame, 2u)));
    sample_distance = GI_SKY_DISTANCE;
  } else if (sample_kind == SAMPLE_GIVEN) {
    direction = given_direction;
    sample_distance = 1000.f;
  } else if (sample_kind == SAMPLE_NEAR) {
    sample_distance = length(given_direction);
    direction = given_direction / sample_distance;
  }
  const float over_start = ceiling_height - (origin.y - ground_height);
  const bool plate = sample_kind == SAMPLE_PLATE && direction.y * FirstRange() > over_start && origin.x + direction.x * (over_start / direction.y) < plate_end
                     && FadeNumber() < (float)plate_share / 255.f;
  if (plate || (ceiling && direction.y * FirstRange() > over_start)) sample_distance = over_start / direction.y;
  const bool sky = sample_distance == GI_SKY_DISTANCE;
  Reservoir made;
  made.light = (sample_kind == SAMPLE_GIVEN) ? given_light : 1.f;
  if (faces) {
    made.light = SkyLight(direction, 1.f, 0.f);
  } else if (sky) {
    made.light /= SkyCalibration(up);
  }
  if (sample_kind == SAMPLE_PLANT && ((id.x >> 3) & 1u) == 0u && all((id.xy & 7u) == uint2(3u, 5u))) made.light *= plant_scale;
  if (sample_kind == SAMPLE_BROKEN && all((id.xy & 15u) == 7u)) made.light = asfloat(0x7F800000u);
  made.hit = origin + direction * sample_distance;
  if ((ceiling || plate) && !sky) made.hit.y = ground_height + ceiling_height;
  made.hit_normal = (((ceiling || plate) && !sky) || sample_kind == SAMPLE_NEAR) ? -up : -direction;
  if (plate || (sample_kind == SAMPLE_STRIPS && sky)) {
    made.light = 0.f;
  } else if (sample_kind == SAMPLE_STRIPS) {
    made.light = (frac(made.hit.x / 4.f) < 0.5f) ? STRIP_LIGHTS[0] : STRIP_LIGHTS[1];
  }
  if (!sky) made.light = ThroughFog(made.light, origin, made.hit);  // its way's haze, as the paths keep it
  made.hit = GlobalPlace(made.hit);
  made.weight = (sample_kind == SAMPLE_NONE) ? 0.f : RTXDI_PI / max(dot(up, direction), 1e-6f);
  made.count = 1.f;
  StoreReservoir(reuse_samples[1u - REUSE_SET], reuse_data[1u - REUSE_SET], id.xy, made, 0.f);
}
#endif
