/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// sun_tests.cpp's probe: src/games/twattila/tw_sun_light.hlsli on the surfaces the game's sun shaders are drawn with, their
// world position rebuilt from the depth as those shaders do. Built by fxc (cs_5_0) and dxc (cs_6_5).
// THROUGH_SHARE: the share cloth lets through (Attila 64's sun draws); SIDE_COSINE: rt_scene.hlsli's function of that name, read out of its
// file by the test, for the file itself needs the helper's scene.
#ifdef THROUGH_SHARE
#define TW_POINT_LIGHT_THROUGH
SIDE_COSINE
#define THROUGH , THROUGH_SHARE
#else
#define THROUGH
#endif
#include "../../src/games/twattila/tw_sun_light.hlsli"

struct SurfaceRecord {
  float4 channel_1;
  float4 channel_2;
  float4 channel_3;
  float4 depth;  // x
};

struct LightRecord {
  float3 light;  // rest + lobe
  float weight;
  float3 lobe;
  float n_dot_l;
};

cbuffer Probe : register(b0) {
  float4x4 inv_view_projection;
  float3 camera_position;
  uint model;
  float3 sun_direction;
  float diffuse_scale;
  float3 sun_colour;
  uint width;
  uint height;
};

StructuredBuffer<SurfaceRecord> surfaces : register(t0);
RWStructuredBuffer<LightRecord> lights : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const uint index = id.y * width + id.x;
  const SurfaceRecord record = surfaces[index];
  const float2 uv = (float2(id.xy) + 0.5f) * (1.f / float2(width, height));
  const float4 world = mul(float4(mad(uv, float2(2.f, -2.f), float2(-1.f, 1.f)), record.depth.x, 1.f), inv_view_projection);
  TwPointLightSurface surface;
  surface.channel_1 = record.channel_1;
  surface.channel_2 = record.channel_2;
  surface.channel_3 = record.channel_3;
  surface.position = world.xyz / world.w;
  surface.model = model;
  float3 colour = sun_colour;
#ifdef COLOUR_HALF
  colour = colour * 0.5f;
#endif
  TwSunLight light = TwSunLightParts(surface, sun_direction, colour, camera_position, diffuse_scale THROUGH);
#ifdef REST_IN_LOBE
  light.lobe += 0.02f * light.rest;
  light.rest *= 0.98f;
#endif
  LightRecord result;
  result.light = light.rest + light.lobe;
  result.lobe = light.lobe;
  result.weight = SunLightWeight(surface, sun_direction, colour, camera_position, diffuse_scale THROUGH);
  result.n_dot_l = dot(normalize(mad(record.channel_1.xyz, 2.f, -1.f)), -sun_direction);
#ifdef HORIZON_CUT
  if (result.n_dot_l <= 0.f) result.light = 0.f;
#endif
  lights[index] = result;
}
