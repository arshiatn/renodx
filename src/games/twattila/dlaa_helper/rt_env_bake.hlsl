/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Bakes the paths' environment map (rt_env.hlsli, R-2383) from the game's ambient cube: the sun texture's texels 3-8
// (rt_sun.cs_5_0.hlsl: +x, -x, +y, -y, +z, -z). The method is RTXPT 1.9.0's, written new here (its files' licence does not
// allow a copy). The passes, in order, a UAV barrier after each dispatch:
//   FitMain            1 group                                      the map as a formula, and whether anything changed
//   BaseMain           MIP 1's side / 8, squared, x 6               MIP 0 at each texel's centre, and MIP 1
//   MipMain            each further MIP: its side / 8, up, squared, x 6
//   ImportanceMain     ENV_IMPORTANCE_SIZE / 16, squared            RTXPT's importance map
//   ImportanceMipMain  each further MIP: its side / 8, up, squared, down to 1 x 1
// RTXPT bakes again when its source changed. Here only the GPU sees the cube, so FitMain writes a D3D12 predicate and the
// host puts the passes after it under SetPredication(env_fit, 0, EQUAL_ZERO). A dispatch past a small MIP's edge writes
// outside the texture, which D3D12 drops.
// Build (build.ps1): dxc -T cs_6_5 -E <pass> -Fh rt_env_<pass>.h -Vn RT_ENV_<PASS>.
Texture2D<float4> sun : register(t2);  // rt_scene.hlsli's
SamplerState alpha_sampler : register(s0);
#include "./rt_env.hlsli"

// The map along w: base + linear . w + quadratic . (w x w), a row each per colour. A surface facing n with all of it open
// gets base + linear . n / 1.5 + quadratic . (n x n) / 4.
struct EnvFit {
  uint2 changed;  // the predicate, 64 bits: 0: the map stands
  uint2 unused;
  float4 base;
  float4 linear_part[3];
  float4 quadratic[3];
  float4 cube[6];  // the texels it was made from
};

RWStructuredBuffer<EnvFit> env_fit : register(u0);
StructuredBuffer<EnvFit> fit : register(t0);
RWTexture2DArray<float4> cube_finer : register(u1);
RWTexture2DArray<float4> cube_coarser : register(u2);
RWTexture2D<float> importance_finer : register(u3);
RWTexture2D<float> importance_coarser : register(u4);

// The lowest value on the unit sphere of base + linear . w + quadratic . (w x w), never above it (a trust region's dual: the
// largest u - sum(linear^2 / (4 (quadratic - u))) for u up to the least quadratic term, halved toward from below).
float3 LowestLight(float3 base, float3 linear_part[3], float3 quadratic[3]) {
  float3 above = min(quadratic[0], min(quadratic[1], quadratic[2]));
  float3 below = above - 0.5f * sqrt(linear_part[0] * linear_part[0] + linear_part[1] * linear_part[1] + linear_part[2] * linear_part[2]);
  [loop]
  for (uint halving = 0u; halving < 32u; ++halving) {
    const float3 middle = 0.5f * (below + above);
    float3 slope = 1.f;
    [unroll]
    for (uint axis = 0u; axis < 3u; ++axis) {
      const float3 gap = 2.f * (quadratic[axis] - middle);
      slope -= select(linear_part[axis] == 0.f, 0.f, linear_part[axis] * linear_part[axis] / (gap * gap));
    }
    const bool3 rising = slope > 0.f;
    below = select(rising, middle, below);
    above = select(rising, above, middle);
  }
  float3 lowest = base + below;
  [unroll]
  for (uint axis = 0u; axis < 3u; ++axis) {
    lowest -= select(linear_part[axis] == 0.f, 0.f, linear_part[axis] * linear_part[axis] / (4.f * (quadratic[axis] - below)));
  }
  return lowest;
}

// The map whose cosine-weighted mean around n comes nearest to the game's ambient there, OpenSky(n) (rt_path.hlsli: the
// cube at n with its y four times over, normalized; texel 6's w 0: at n): OpenSky's part up to degree 2, each degree over
// what a cosine lobe leaves of it: 1, 2/3, 1/4 [Ramamoorthi & Hanrahan 2001, "An Efficient Representation for Irradiance
// Environment Maps", eq. 7-9]. No map gives the rest: a cosine lobe leaves nothing of the odd degrees from 3 on (the same,
// eq. 8), which opposite faces of two colours always have, and 1/24 and less of the even ones from 4 on.
// With the 4x, K(y) = 1 + 15 y^2 and integrals over y in [0, 1] (without: K = 1, the 16 a 1):
//   side_mean   (1 - Int 16 y^2 / K) / 2            a side axis's mean over the sphere
//   side_slope  4 / pi Int (1 - y^2)^1.5 / K        up_slope 3 Int 16 y^3 / K
//   up_bend     5 Int 16 y^2 / K (3 y^2 - 1) / 2    side_bend 15 / 16 Int (1 - y^2)^2 / K
// Some cubes would need light below 0 somewhere (night1's recording; no other Attila one). The degrees 1 and 2 are then
// lowered to 1 / (1 + 4 k) and 1 / (1 + 36 k) with the least k that leaves none below 0, the same for the three colours
// [Sloan 2008, "Stupid Spherical Harmonics (SH) Tricks", Windowing: 1 / (1 + k l^2 (l + 1)^2); Sloan 2017, "Deringing
// Spherical Harmonics", 2.4 and 3: the search and the one window]: the mean stays the game's. Cut off at 0 alone, as
// RTXPT's GenerateTexel does, such a sky came out up to 13 % brighter (a night battle's cube).
// [OURS: the fit: RTXPT reads an HDR sky, the game has six colours.]
// Written as differences from +y / -y's mean: a cube of one colour gives that colour to the bit.
[numthreads(1, 1, 1)]
void FitMain() {
  float4 cube[6];
  bool changed = false;
  [unroll]
  for (uint side = 0u; side < 6u; ++side) {
    cube[side] = sun[uint2(3u + side, 0u)];
    changed = changed || any(asuint(cube[side]) != asuint(env_fit[0].cube[side]));
  }
  env_fit[0].changed = uint2(changed ? 1u : 0u, 0u);
  if (!changed) return;

  const bool stretched = cube[3].w != 0.f;
  const float side_mean = stretched ? 0.148179257f : 0.333333333f;
  const float side_slope = stretched ? 0.36f : 0.75f;
  const float up_slope = stretched ? 1.304257203f : 0.75f;
  const float up_bend = stretched ? 0.555742205f : 0.666666667f;
  const float side_bend = stretched ? 0.254691848f : 0.5f;

  float3 mean[3];
  float3 half_difference[3];
  [unroll]
  for (uint axis = 0u; axis < 3u; ++axis) {
    const float3 positive = max(cube[axis * 2u].rgb, 0.f);
    const float3 negative = max(cube[axis * 2u + 1u].rgb, 0.f);
    mean[axis] = 0.5f * (positive + negative);
    half_difference[axis] = 0.5f * (positive - negative);
  }
  const float3 base = mean[1] + side_mean * ((mean[0] - mean[1]) + (mean[2] - mean[1]));
  const float3 linear_part[3] = {1.5f * side_slope * half_difference[0], 1.5f * up_slope * half_difference[1], 1.5f * side_slope * half_difference[2]};
  const float3 up = 4.f * up_bend * 0.5f * ((mean[1] - mean[0]) + (mean[1] - mean[2]));
  const float3 across = 4.f * side_bend * (mean[0] - mean[2]);
  const float3 quadratic[3] = {across - 0.5f * up, up, -across - 0.5f * up};

  // The window as the share the degree 1 keeps (k = (1 / share - 1) / 4): 1 where nothing is below 0, else the largest of
  // 24 halvings that leaves nothing there.
  float share = 1.f;
  if (any(LowestLight(base, linear_part, quadratic) < 0.f)) {
    share = 0.f;
    float too_much = 1.f;
    [loop]
    for (uint halving = 0u; halving < 24u; ++halving) {
      const float tried = 0.5f * (share + too_much);
      const float tried_quadratic = tried / (9.f - 8.f * tried);
      const float3 tried_linear[3] = {linear_part[0] * tried, linear_part[1] * tried, linear_part[2] * tried};
      const float3 tried_bend[3] = {quadratic[0] * tried_quadratic, quadratic[1] * tried_quadratic, quadratic[2] * tried_quadratic};
      if (all(LowestLight(base, tried_linear, tried_bend) >= 0.f)) {
        share = tried;
      } else {
        too_much = tried;
      }
    }
  }
  env_fit[0].base = float4(base, share);
  [unroll]
  for (uint row = 0u; row < 3u; ++row) {
    env_fit[0].linear_part[row] = float4(linear_part[row] * share, 0.f);
    env_fit[0].quadratic[row] = float4(quadratic[row] * (share / (9.f - 8.f * share)), 0.f);
  }
  [unroll]
  for (uint texel = 0u; texel < 6u; ++texel) env_fit[0].cube[texel] = cube[texel];
}

// Into an RGBA16F texel: within 0 and fp16's largest [NV: RTXPT Rtxpt\Lighting\Distant\EnvMapBaker.hlsl:162-165], and
// at the nearest half: a typed store rounds toward zero (D3D11.3 3.2.2; rt_scene.hlsli F32ToF16Nearest), which over the MIP
// chain would darken the sky MIP by MIP and leave a cube of one colour a step below it.
float4 Stored(float3 light) {
  return float4(min(asfloat((asuint(max(light, 0.f)) + 0x1000u) & ~0x1FFFu), 65504.f), 1.f);
}

// The solid angles of a cube face's 2 x 2 texels from `texel` on (x across, y down: 00, 10, 01, 11), `side` texels a face:
// each from its corners' areas atan2(x y, sqrt(x^2 + y^2 + 1)) [NV: RTXPT
// Rtxpt\Shaders\Libraries\LightsBaker\CubemapUtils.hlsli:49-107].
float4 TexelAngles(uint2 texel, uint side) {
  const float3 x = (float3(0.f, 1.f, 2.f) + texel.x) * (2.f / side) - 1.f;
  const float3 y = (float3(0.f, 1.f, 2.f) + texel.y) * (2.f / side) - 1.f;
  const float3 top = atan2(x * y.x, sqrt(x * x + y.x * y.x + 1.f));
  const float3 middle = atan2(x * y.y, sqrt(x * x + y.y * y.y + 1.f));
  const float3 bottom = atan2(x * y.z, sqrt(x * x + y.z * y.z + 1.f));
  const float2 upper = (middle.yz - middle.xy) - (top.yz - top.xy);
  const float2 lower = (bottom.yz - bottom.xy) - (middle.yz - middle.xy);
  return max(abs(float4(upper, lower)), 1e-6f);
}

[numthreads(8, 8, 1)]
void BaseMain(uint3 id : SV_DispatchThreadID) {
  uint side;
  uint height;
  uint faces;
  cube_finer.GetDimensions(side, height, faces);
  const float4 angles = TexelAngles(id.xy * 2u, side);
  float3 sum = 0.f;
  [unroll]
  for (uint child = 0u; child < 4u; ++child) {
    const uint2 texel = id.xy * 2u + uint2(child & 1u, child >> 1);
    const float2 place = (float2(texel) + 0.5f) * (2.f / side) - 1.f;
    float3 direction;
    switch (id.z) {
      case 0u:  direction = float3(1.f, -place.y, -place.x); break;
      case 1u:  direction = float3(-1.f, -place.y, place.x); break;
      case 2u:  direction = float3(place.x, 1.f, place.y); break;
      case 3u:  direction = float3(place.x, -1.f, -place.y); break;
      case 4u:  direction = float3(place.x, -place.y, 1.f); break;
      default:  direction = float3(-place.x, -place.y, -1.f); break;
    }
    direction = normalize(direction);
    float3 light = fit[0].base.rgb;
    [unroll]
    for (uint axis = 0u; axis < 3u; ++axis) {
      light += (fit[0].linear_part[axis].rgb + fit[0].quadratic[axis].rgb * direction[axis]) * direction[axis];
    }
    cube_finer[uint3(texel, id.z)] = Stored(light);
    sum += light * angles[child];
  }
  cube_coarser[id] = Stored(sum / (angles.x + angles.y + angles.z + angles.w));
}

[numthreads(8, 8, 1)]
void MipMain(uint3 id : SV_DispatchThreadID) {
  uint side;
  uint height;
  uint faces;
  cube_finer.GetDimensions(side, height, faces);
  const float4 angles = TexelAngles(id.xy * 2u, side);
  float3 sum = 0.f;
  [unroll]
  for (uint child = 0u; child < 4u; ++child) {
    sum += cube_finer[uint3(id.xy * 2u + uint2(child & 1u, child >> 1), id.z)].rgb * angles[child];
  }
  cube_coarser[id] = Stored(sum / (angles.x + angles.y + angles.z + angles.w));
}

// A texel's importance: the mean of luminance and average of 4 x 4 directions of its square [NV: RTXPT
// Rtxpt\Lighting\Distant\EnvMapImportanceSamplingBaker.hlsl:16 (16 a texel), :70-85]. Not RTXPT's radiance map beside it:
// its environment quads (NEE-AT) read that one.
[numthreads(16, 16, 1)]
void ImportanceMain(uint3 id : SV_DispatchThreadID) {
  float sum = 0.f;
  [loop]
  for (uint sample_index = 0u; sample_index < 16u; ++sample_index) {
    const float2 place = float2(id.xy * 4u + uint2(sample_index & 3u, sample_index >> 2)) + 0.5f;
    const float3 light = env_map.SampleLevel(alpha_sampler, EnvDirection(place / (ENV_IMPORTANCE_SIZE * 4u)), 0.f).rgb;
    sum += dot(light, float3(0.2126f, 0.7152f, 0.0722f) + 0.333333333f) * 0.5f;
  }
  importance_finer[id.xy] = sum / 16.f;
}

[numthreads(8, 8, 1)]
void ImportanceMipMain(uint3 id : SV_DispatchThreadID) {
  const uint2 texel = id.xy * 2u;
  importance_coarser[id.xy] = 0.25f * (importance_finer[texel] + importance_finer[texel + uint2(1u, 0u)] + importance_finer[texel + uint2(0u, 1u)]
                                       + importance_finer[texel + 1u]);
}
