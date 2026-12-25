/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The store of torch light in space for smoke (rt_smoke_light.cs_6_5.hlsl): cells across the picture, slices between the camera's
// near plane and `range` metres behind it, thinner near the camera [NV: RTX Remix, dxvk-remix a437ee8 rtx/utility/froxel.slangh:
// the slice's distance grows with its square]. Its slice rule stands once more in ../rt_smoke_light.hlsli, the smoke's own reader
// (test/tw_smoke_light holds the two together).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_LIGHT_HLSLI_

// The two sets as read: rgb the torches' light on a white wall that faces them, a the sun's share; the cells' age as a share of
// SMOKE_HISTORY_FRAMES [NV: RTX Remix volume_integrator.slangh:122].
Texture2DArray<float4> smoke_light_read[2] : register(t0, space4);
Texture2DArray<float> smoke_age_read[2] : register(t2, space4);
Texture2DArray<float> smoke_all_read[2] : register(t6, space4);  // the torches' brightness without their shadows
SamplerState smoke_light_linear : register(s1);  // linear, clamp

static const uint SMOKE_HISTORY_FRAMES = 128u;  // [NV: RTX Remix rtx_global_volumetrics.h maxAccumulationFrames]

// The place of the store's camera at `uvz` (across the picture, down it, and the slice's share of all) for the camera at `camera`
// with rows 0, 1 and 3 of its view-projection: on the line where clip x and y stand to w as the picture's place asks.
float3 SmokeCellPlace(float3 uvz, float3 camera, float4 row_x, float4 row_y, float4 row_w, float near, float range) {
  const float2 ndc = uvz.xy * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float3 along = cross(row_x.xyz - ndc.x * row_w.xyz, row_y.xyz - ndc.y * row_w.xyz);
  const float depth = near + uvz.z * uvz.z * range;
  return camera + along * ((depth - (dot(camera, row_w.xyz) + row_w.w)) / dot(along, row_w.xyz));
}

// The other way: where `place` is in the store of a camera; its picture's place is not limited, z is 0 up to the near plane.
float3 SmokeCellOf(float3 place, float4 row_x, float4 row_y, float4 row_w, float near, float range) {
  const float4 at = float4(place, 1.f);
  const float depth = dot(at, row_w);
  return float3(float2(dot(at, row_x), dot(at, row_y)) / max(depth, 1.0001e-6f) * float2(0.5f, -0.5f) + 0.5f, sqrt(max(depth - near, 0.f) / range));
}

// The light, the age (in frames) and the brightness without shadows of set `set` at `uvz`: smooth across by the sampler, between the two nearest slices by hand
// (Direct3D 11 shares no texture of three dimensions, so the store is an array).
float4 SmokeLightOf(uint set, float3 uvz, float slices, out float age, out float whole) {
  const float slice = clamp(uvz.z * slices - 0.5f, 0.f, slices - 1.f);
  const float3 lower = float3(uvz.xy, floor(slice));
  const float3 upper = float3(uvz.xy, min(lower.z + 1.f, slices - 1.f));
  const float share = slice - lower.z;
  age = (float)SMOKE_HISTORY_FRAMES * lerp(smoke_age_read[set].SampleLevel(smoke_light_linear, lower, 0.f), smoke_age_read[set].SampleLevel(smoke_light_linear, upper, 0.f), share);
  whole = lerp(smoke_all_read[set].SampleLevel(smoke_light_linear, lower, 0.f), smoke_all_read[set].SampleLevel(smoke_light_linear, upper, 0.f), share);
  return lerp(smoke_light_read[set].SampleLevel(smoke_light_linear, lower, 0.f), smoke_light_read[set].SampleLevel(smoke_light_linear, upper, 0.f), share);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_LIGHT_HLSLI_
