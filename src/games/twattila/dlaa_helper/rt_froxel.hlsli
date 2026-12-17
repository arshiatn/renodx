/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch Light in Fog and Smoke's light volume (U6f, d_u6f_1216_v3.md): RTX Remix's RTX Volumetrics [NV: dxvk-remix
// 2b11a1a: rtx_global_volumetrics.h / .cpp, volume_integrate.slangh, froxel.slangh] on the helper's lights. Two froxel
// grids in view z from the camera's near plane, slices z(s) = near + D (s / N)^2: a light-pick (ReSTIR) grid of RTXDI DI
// reservoirs, a quarter of the cache's columns each way, its camera widened by the guard band; and the radiance cache,
// Remix's SH luma + CoCg + age, averaged over frames. rt_froxel.hlsl's passes build it; rt_fog's FOG_VOLUME
// twin reads its radial integral (after rt_scene.hlsli and rt_camera.hlsli: b0, b3, the sun texture's camera).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FROXEL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FROXEL_HLSLI_

// rt_d3d12.hpp FroxelGrid (b1, the dispatch's root constants): the grids' sizes, the flags below, the last volume
// frame's near face.
cbuffer FroxelGrid : register(b1) {
  uint froxel_width;
  uint froxel_height;
  uint froxel_slices;
  uint light_width;
  uint light_height;
  uint light_slices;
  uint froxel_flags;
  float froxel_previous_near;
};
// rt_d3d12.hpp FroxelCamera (b2): the last volume frame's grid camera (unjittered rows), this request's clip jitter (the
// addon's rows 0 / 1 carry jitter x row 3), slice 0's near face and the range (view z, metres).
cbuffer FroxelCamera : register(b2) {
  float4 froxel_previous[4];
  float2 froxel_jitter;
  float froxel_near;
  float froxel_range;
};

static const uint FROXEL_HISTORY = 1u;    // the last frame built this grid: temporal and spatial reuse, the cache's history
static const uint FROXEL_PARITY = 2u;     // the cache's set written this frame (the other holds the history, then the integral)
static const uint FROXEL_POOL = 4u;       // candidates uniform over every light (Remix's pool), else the ReGIR cells
static const uint FROXEL_NO_INITIAL_VISIBILITY = 8u;  // arm IV0
static const uint FROXEL_RAY_TRACED = 16u;            // arm RT: RTXDI's RAY_TRACED bias correction, temporal and spatial
static const uint FROXEL_FRAMES_32 = 32u;             // the cache's average over 32 frames, else 128
static const uint FROXEL_ARRAY = 64u;                 // write the addon's particle array (u97)
static const uint FROXEL_FAR_STREAM = 128u;           // arm A: today's stream past the grid (rt_fog)
static const uint FROXEL_OFFSET_ZERO = 256u;          // rt_fog reads at the surface (information: no leak guard)
static const uint FROXEL_DUPLICATION = 512u;          // arm DUP: [P26 §5]'s duplication maps lower the temporal cap
static const uint FROXEL_PAIRED = 1024u;              // arm PAIR: [P26 §3]'s paired neighbours, RTXDI's pairwise MIS
static const uint FROXEL_SUN = 2048u;                 // arm F2 (information): the sun's visibility in the cache, rt_fog's shafts

// [NV: h:87, cpp:657] the light grid's camera widened by the guard band; [NV: h:104, fx:85-95] the depth exponent.
static const float FROXEL_GUARD_BAND = 1.1f;

// The cache's two sets as read (the integrate's history, the column's input, rt_fog's integral) and the hardware
// trilinear filter (linear, clamped) [NV: Remix's cache reads, volume_integrate.slangh:80-90].
Texture3D<float4> froxel_y_read[2] : register(t18);
Texture3D<float2> froxel_cocg_read[2] : register(t20);
Texture3D<float> froxel_age_read[2] : register(t22);
Texture3D<float> froxel_sun_read[2] : register(t25);  // arm F2's sun visibility (R16F), its integral as the luma's
SamplerState froxel_sampler : register(s1);

// The grid camera's row `row` (0-3): this request's view_projection less the jitter (rows 0 / 1 less jitter x row 3, the
// inverse of the addon's add) [NV: Remix's grid camera is unjittered, volume_integrate.slangh:73-78].
float4 FroxelRow(uint row) {
  if (row == 0u) return view_projection[0] - froxel_jitter.x * view_projection[3];
  if (row == 1u) return view_projection[1] - froxel_jitter.y * view_projection[3];
  return view_projection[row];
}

// The view z of slice coordinate `slice` of `slices` (depthSliceToViewZ, exponent 2) and back (viewZToDepthSlice)
// [NV: froxel.slangh:85-100].
float SliceZ(float slice, uint slices, float near, float range) {
  const float share = saturate(slice / (float)slices);
  return near + share * share * range;
}
float SliceOf(float z, uint slices, float near, float range) {
  return sqrt(saturate((z - near) / range)) * (float)slices;
}

// The direction of the line through the camera where clip.x = ndc.x clip.w and clip.y = ndc.y clip.w meet (rows r0, r1,
// r3), toward w > 0 (rt_fog's sky ray), unnormalised.
float3 NdcDirection(float2 ndc, float4 r0, float4 r1, float4 r3) {
  const float3 along = cross(r0.xyz - ndc.x * r3.xyz, r1.xyz - ndc.y * r3.xyz);
  return along * ((dot(along, r3.xyz) < 0.f) ? -1.f : 1.f);
}

// The world point at `ndc` and view z `z` of the camera rows r0, r1, r3, the camera at `camera`.
float3 GridPoint(float2 ndc, float z, float3 camera, float4 r0, float4 r1, float4 r3) {
  const float3 direction = NdcDirection(ndc, r0, r1, r3);
  return camera + direction * ((z - (dot(camera, r3.xyz) + r3.w)) / dot(direction, r3.xyz));
}

// Where the column integral (FROXEL_COLUMN: texel s holds the integral to slice s's far face) is read for the integral to
// the world point `at` (design 4.4 step 7): xyz the cache coordinate of one hardware-trilinear fetch, w its factor. In
// slice s > 0 the fetch sits at w = (s - 0.5 + f) / N, f the physical fraction of the slice before `at`: between texels s - 1
// and s, exact for the slice's constant light up to the filter's 8-bit weights (D3D11_SUBTEXEL_FRACTIONAL_BIT_COUNT: within
// 1/512 of the slice's increment); in slice 0 (and the camera-to-near stretch) texel 0 x z / z_far(0)
// [OURS: the read convention; Remix's composite is a random march, cmp:442-490].
float4 VolumeRead(float3 at, float4 r0, float4 r1, float4 r3) {
  const float4 clip = float4(dot(float4(at, 1.f), r0), dot(float4(at, 1.f), r1), 0.f, dot(float4(at, 1.f), r3));
  const float2 uv = clip.xy / max(clip.w, 1e-6f) * float2(0.5f, -0.5f) + 0.5f;
  const float z = max(clip.w, 0.f);
  const uint slice = min((uint)SliceOf(z, froxel_slices, froxel_near, froxel_range), froxel_slices - 1u);
  const float z_near = SliceZ((float)slice, froxel_slices, froxel_near, froxel_range);
  const float z_far = SliceZ((float)slice + 1.f, froxel_slices, froxel_near, froxel_range);
  if (slice == 0u) return float4(uv, 0.5f / (float)froxel_slices, saturate(z / z_far));
  const float fraction = saturate((z - z_near) / max(z_far - z_near, 1e-6f));
  return float4(uv, ((float)slice - 0.5f + fraction) / (float)froxel_slices, 1.f);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FROXEL_HLSLI_
