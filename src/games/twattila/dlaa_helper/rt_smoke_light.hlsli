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

// The two sets as read: r the brightness of the torches' light on a white wall that faces them, g and b its colour as Co and Cg [NV: RTX Remix
// spherical_harmonics.slangh:25-26, :66-73, the luminance apart from the chrominance; hers is YCoCg's own, this one Rec. 709's, which the light
// without shadows is summed by], a the sun's share times its samples (a store of the sun alone, two channels: x that, y its samples); the cells'
// age as a share of SMOKE_HISTORY_FRAMES [NV: RTX Remix volume_integrator.slangh:122].
Texture2DArray<float4> smoke_light_read[2] : register(t0, space4);
Texture2DArray<float> smoke_age_read[2] : register(t2, space4);
Texture2DArray<float2> smoke_all_read[2] : register(t6, space4);  // the torches' brightness without their shadows; the sun's samples
SamplerState smoke_light_linear : register(s1);  // linear, clamp

// The torches by the ground they reach (rt_light_list.hpp TorchGrid): cell n's are entries starts[n] to starts[n + 1] of the
// other buffer, each a torch's number in the frame's list, in the list's order.
Buffer<uint> torch_grid_starts : register(t4, space4);
Buffer<uint> torch_grid_torches : register(t5, space4);

static const uint TORCH_GRID_CELLS = 160u;  // rt_light_list.hpp
static const float TORCH_GRID_CELL = 16.f;  // metres

#if defined(PATH_REGIR)
// The game's own light of `torch` at `distance` metres, without a surface's angle.
float TorchFalloff(ListedLight torch, float light_distance) {
  const float falloff = saturate(1.f - (light_distance / max(torch.place.w, 1e-3f)));
  return ((torch.kind & LIGHT_LINEAR) != 0u) ? falloff : (falloff * falloff);
}
#endif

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

// The age (in frames) of set `set` at `uvz`: smooth across by the sampler, between the two nearest slices by hand (Direct3D 11 shares no
// texture of three dimensions, so the store is an array).
float SmokeAgeOf(uint set, float3 uvz, float slices) {
  const float slice = clamp(uvz.z * slices - 0.5f, 0.f, slices - 1.f);
  const float lower = floor(slice);
  return (float)SMOKE_HISTORY_FRAMES * lerp(smoke_age_read[set].SampleLevel(smoke_light_linear, float3(uvz.xy, lower), 0.f),
                                            smoke_age_read[set].SampleLevel(smoke_light_linear, float3(uvz.xy, min(lower + 1.f, slices - 1.f)), 0.f), slice - lower);
}

// Set `set`'s four averages and the two beside them at `uvz`, as SmokeAgeOf reads its age.
float4 SmokeStoredAt(uint set, float3 uvz, float slices, out float2 samples) {
  const float slice = clamp(uvz.z * slices - 0.5f, 0.f, slices - 1.f);
  const float3 lower = float3(uvz.xy, floor(slice));
  const float3 upper = float3(uvz.xy, min(lower.z + 1.f, slices - 1.f));
  samples = lerp(smoke_all_read[set].SampleLevel(smoke_light_linear, lower, 0.f), smoke_all_read[set].SampleLevel(smoke_light_linear, upper, 0.f), slice - lower.z);
  return lerp(smoke_light_read[set].SampleLevel(smoke_light_linear, lower, 0.f), smoke_light_read[set].SampleLevel(smoke_light_linear, upper, 0.f), slice - lower.z);
}

// Set `set`'s four averages and the two beside them (`samples`: smoke_all_read's) at `at` (cells; a cell's middle is .5), sharp in all three directions: a smooth read once a
// frame spreads the memory through the walls while the camera turns. A cubic with central slopes, one direction after the other [Fedkiw, Stam,
// Jensen 2001, "Visual Simulation of Smoke", appendix B], across by nine smooth reads for the 16 cells [NV: Donut taa_cs.hlsl:87-120].
float4 SmokeKept(uint set, float3 at, float3 cells, out float2 samples) {
  const float3 middle = floor(at - 0.5f) + 0.5f;
  const float3 f = saturate(at - middle);
  const float3 w0 = f * f - 0.5f * (f * f * f + f);
  const float3 w1 = 1.5f * f * f * f - 2.5f * f * f + 1.f;
  const float3 w3 = 0.5f * (f * f * f - f * f);
  const float3 w2 = 1.f - w0 - w1 - w3;
  const float2 w12 = w1.xy + w2.xy;
  const float2 places[3] = {(middle.xy - 1.f) / cells.xy, (middle.xy + w2.xy / w12) / cells.xy, (middle.xy + 2.f) / cells.xy};
  const float2 shares[3] = {w0.xy, w12, w3.xy};
  const float slices[4] = {w0.z, w1.z, w2.z, w3.z};
  float4 light = 0.f;
  samples = 0.f;
  [unroll] for (uint z = 0u; z < 4u; ++z) {
    const float slice = clamp(middle.z - 1.5f + (float)z, 0.f, cells.z - 1.f);
    [unroll] for (uint y = 0u; y < 3u; ++y) {
      [unroll] for (uint x = 0u; x < 3u; ++x) {
        const float3 place = float3(places[x].x, places[y].y, slice);
        const float share = shares[x].x * shares[y].y * slices[z];
        light += share * smoke_light_read[set].SampleLevel(smoke_light_linear, place, 0.f);
        samples += share * smoke_all_read[set].SampleLevel(smoke_light_linear, place, 0.f);
      }
    }
  }
  // Between the least and the greatest of the eight cells round the point [NV: GPU Gems 3, 30.2.3, the bound of its sharper step]: cut at 0
  // alone, a sharp read gains light every time.
  float4 least = 1e30f;
  float4 most = -1e30f;
  float2 fewest_samples = 1e30f;
  float2 most_samples = -1e30f;
  [unroll] for (uint corner = 0u; corner < 8u; ++corner) {
    const uint3 cell = (uint3)clamp(int3(middle - 0.5f) + int3(corner & 1u, (corner >> 1u) & 1u, corner >> 2u), 0, int3(cells) - 1);
    const float4 value = smoke_light_read[set][cell];
    const float2 value_samples = smoke_all_read[set][cell];
    least = min(least, value);
    most = max(most, value);
    fewest_samples = min(fewest_samples, value_samples);
    most_samples = max(most_samples, value_samples);
  }
  samples = clamp(samples, fewest_samples, most_samples);
  return clamp(light, least, most);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_LIGHT_HLSLI_
