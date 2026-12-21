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
//   CompressMain       each MIP: its side / 32, up, squared, x 6    BC6U blocks, then copied into the map the rays read
//   ImportanceMain     ENV_IMPORTANCE_SIZE / 16, squared            RTXPT's importance map, from the RGBA16F cube
//   ImportanceMipMain  each further MIP: its side / 8, up, squared, down to 1 x 1
// RTXPT bakes again when its source changed. [OURS: only the GPU sees the game's cube, so FitMain writes a D3D12 predicate and
// the host puts the passes after it, the copies too, under SetPredication(env_fit, 0, EQUAL_ZERO).] A dispatch past a small
// MIP's edge writes outside the texture, which D3D12 drops.
// Build (build.ps1): dxc -T cs_6_5 -E <pass> -Fh rt_env_<pass>.h -Vn RT_ENV_<PASS>.
Texture2D<float4> sun : register(t2);  // rt_scene.hlsli's
SamplerState alpha_sampler : register(s0);
#include "./rt_env.hlsli"

RWStructuredBuffer<EnvFit> fit_out : register(u0);  // env_fit, for FitMain
RWTexture2DArray<float4> cube_finer : register(u1);
RWTexture2DArray<float4> cube_coarser : register(u2);
RWTexture2D<float> importance_finer : register(u3);
RWTexture2D<float> importance_coarser : register(u4);
RWTexture2DArray<uint4> cube_blocks : register(u5);  // a BC6U block a texel

// The lowest value on the unit sphere of base + linear . w + quadratic . (w x w), never above it. [OURS: a trust region's
// dual: the largest u - sum(linear^2 / (4 (quadratic - u))) for u up to the least quadratic term, halved toward from below.
// Exact for three separate axes; Sloan 2017 searches along directions. At that u every gap is at least half its axis's
// linear part: opposite faces one fp32 step apart round the gap to 0, which would put every such sky below 0.]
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
    lowest -= select(linear_part[axis] == 0.f, 0.f, linear_part[axis] * linear_part[axis] / (4.f * max(quadratic[axis] - below, 0.5f * abs(linear_part[axis]))));
  }
  return lowest;
}

// The map whose cosine-weighted mean around n is the part up to degree 2 of the game's ambient there, OpenSky(n)
// (rt_path.hlsli: the cube at n with its y four times over, normalized; texel 6's w 0: at n): each degree over what a cosine
// lobe leaves of it: 1, 2/3, 1/4 [Ramamoorthi & Hanrahan 2001, "An Efficient Representation for Irradiance Environment
// Maps", eq. 7-9]. No map gives all of it: a cosine lobe leaves nothing of the odd degrees from 3 on (the same, eq. 8), which
// opposite faces of two colours always have, and 1/24 and less of the even ones from 4 on. EnvReceiver gives the rest.
// With the 4x, K(y) = 1 + 15 y^2 and integrals over y in [0, 1] (without: K = 1, the 16 a 1):
//   side_mean   (1 - Int 16 y^2 / K) / 2            a side axis's mean over the sphere
//   side_slope  4 / pi Int (1 - y^2)^1.5 / K        up_slope 3 Int 16 y^3 / K
//   up_bend     5 Int 16 y^2 / K (3 y^2 - 1) / 2    side_bend 15 / 16 Int (1 - y^2)^2 / K
// Some cubes would need light below 0 somewhere (night1's recording; no other Attila one). The degrees 1 and 2 are then
// lowered to 1 / (1 + 4 k) and 1 / (1 + 36 k) with a k that leaves none below 0, the same for the three colours
// [Sloan 2008, "Stupid Spherical Harmonics (SH) Tricks", Windowing: 1 / (1 + k l^2 (l + 1)^2); Sloan 2017, "Deringing
// Spherical Harmonics", 2.4 and 3: the search and the one window]: the mean stays the game's. Cut off at 0 alone, as
// RTXPT's GenerateTexel does, such a sky came out 11 to 15 % brighter (a night battle's cube).
// [OURS: the fit: RTXPT reads an HDR sky, the game lights with six colours. The six colours as they are would do too, with
// EnvReceiver above them, but its factor then lies further from 1 (night1's mean distance 0.31, here 0.23; day1 0.15, 0.07),
// so a surface that sees a part of the sky would get its colour further off.]
// Written as differences from +y / -y's mean: a cube of one colour gives that colour to the bit.
[numthreads(1, 1, 1)]
void FitMain() {
  float4 cube[6];
  bool changed = false;
  [unroll]
  for (uint side = 0u; side < 6u; ++side) {
    cube[side] = sun[uint2(3u + side, 0u)];
    changed = changed || any(asuint(cube[side]) != asuint(fit_out[0].cube[side]));
  }
  fit_out[0].changed = uint2(changed ? 1u : 0u, 0u);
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

  // The window as the share the degree 1 keeps (k = (1 / share - 1) / 4): 1 where nothing is below 0, else what 24 halvings
  // find that leaves nothing there.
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
  fit_out[0].base = float4(base, share);
  [unroll]
  for (uint row = 0u; row < 3u; ++row) {
    fit_out[0].linear_part[row] = float4(linear_part[row] * share, 0.f);
    fit_out[0].quadratic[row] = float4(quadratic[row] * (share / (9.f - 8.f * share)), 0.f);
  }
  [unroll]
  for (uint texel = 0u; texel < 6u; ++texel) fit_out[0].cube[texel] = cube[texel];
}

// Into an RGBA16F texel: within 0 and fp16's largest [NV: RTXPT Rtxpt\Lighting\Distant\EnvMapBaker.hlsl:162-165]. [OURS: and
// at the nearest half (from 6.1e-5 up): a typed store rounds toward zero (D3D11.3 3.2.2; rt_scene.hlsli F32ToF16Nearest),
// which over the MIP chain would darken the sky MIP by MIP and leave a cube of one colour a step below it.]
float4 Stored(float3 light) {
  return float4(min(asfloat((asuint(max(light, 0.f)) + 0x1000u) & ~0x1FFFu), 65504.f), 1.f);
}

// The solid angles of a cube face's 2 x 2 texels from `texel` on (x across, y down: 00, 10, 01, 11), `side` texels a face:
// each from its corners' areas atan2(x y, sqrt(x^2 + y^2 + 1)) [NV: RTXPT
// Rtxpt\Shaders\Libraries\LightsBaker\CubemapUtils.hlsli:45-95].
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
    float3 light = env_fit[0].base.rgb;
    [unroll]
    for (uint axis = 0u; axis < 3u; ++axis) {
      light += (env_fit[0].linear_part[axis].rgb + env_fit[0].quadratic[axis].rgb * direction[axis]) * direction[axis];
    }
    const float4 stored = Stored(light);
    cube_finer[uint3(texel, id.z)] = stored;
    sum += stored.rgb * angles[child];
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

// The places 0 to 15 of a block's texels on the line from `first` to `last`, by the halves' bits, in which the format blends.
// Ends of the same half divide by zero, as RTXPT's do: the clamp makes 0 or 15 of it.
void BlockPlaces(float3 texels[16], float3 first, float3 last, out uint places[16]) {
  const float3 reach = last - first;
  const float3 along = reach / (reach.x + reach.y + reach.z);
  const float start = f32tof16(dot(first, along));
  const float span = f32tof16(dot(last, along)) - start;
  [unroll]
  for (uint texel = 0u; texel < 16u; ++texel) {
    places[texel] = (uint)clamp((f32tof16(dot(texels[texel], along)) - start) / span * 14.93333f + 0.03333f + 0.5f, 0.f, 15.f);
  }
}

// A MIP's 4 x 4 texel blocks into BC6U, all in the mode with one region, two 10-bit end colours and 4-bit places (D3D11.3
// 19.5.13, mode 11): RTXPT's default, "Fast" [NV: RTXPT Rtxpt\Lighting\Distant\EnvMapBaker.h:201, EnvMapBaker.cpp:642-677],
// by its steps, written new here [BC6UCompress.hlsl:179-202, :235-276, :324-415; Krzysztof Narkowicz's GPURealTimeBC6H]: the
// block's least and largest colour, drawn in by up to 1/32 where a single texel sets them, then the end colours that fit all
// texels best by least squares, then the places. An end colour is stored as its half's bits over 31, rounded down, and reads
// back as 31 times that + 15: a cube of one colour comes out up to 1.5 % off, the same everywhere.
[numthreads(8, 8, 1)]
void CompressMain(uint3 id : SV_DispatchThreadID) {
  float3 texels[16];
  float3 least = 65504.f;
  float3 largest = 0.f;
  [unroll]
  for (uint texel = 0u; texel < 16u; ++texel) {
    texels[texel] = cube_finer[uint3(id.xy * 4u + uint2(texel & 3u, texel >> 2), id.z)].rgb;
    least = min(least, texels[texel]);
    largest = max(largest, texels[texel]);
  }

  float3 second_least = largest;
  float3 second_largest = least;
  [unroll]
  for (uint other = 0u; other < 16u; ++other) {
    second_least = min(second_least, select(texels[other] == least, second_least, texels[other]));
    second_largest = max(second_largest, select(texels[other] == largest, second_largest, texels[other]));
  }
  const float3 log_least = log2(least + 1.f);
  const float3 log_largest = log2(largest + 1.f);
  const float3 margin = (log_largest - log_least) / 32.f;
  // [OURS: held in the block's range already here, as the fit below holds them: exp2(log2()) is not exact, and a block of one
  // colour has no fit: it would be stored a step too low now and then, and black could go below 0, into the next channel's bits.
  // Every other block is RTXPT's, bit for bit.]
  float3 first = clamp(exp2(log_least + min(log2(second_least + 1.f) - log_least, margin)) - 1.f, least, largest);
  float3 last = clamp(exp2(log_largest - min(log_largest - log2(second_largest + 1.f), margin)) - 1.f, least, largest);

  uint places[16];
  BlockPlaces(texels, first, last, places);
  float3 first_sum = 0.f;
  float3 last_sum = 0.f;
  float3 weights = 0.f;  // of first x first, last x last, first x last
  [unroll]
  for (uint fitted = 0u; fitted < 16u; ++fitted) {
    const float toward_last = places[fitted] / 15.f;
    const float toward_first = 1.f - toward_last;
    const float3 bits = f32tof16(texels[fitted]);
    first_sum += toward_first * bits;
    last_sum += toward_last * bits;
    weights += float3(toward_first * toward_first, toward_last * toward_last, toward_first * toward_last);
  }
  const float determinant = weights.x * weights.y - weights.z * weights.z;
  if (abs(determinant) > 1e-5f) {
    const float scale = rcp(determinant);
    first = clamp(f16tof32((uint3)clamp(scale * (first_sum * weights.y - last_sum * weights.z), 0.f, 31743.f)), least, largest);
    last = clamp(f16tof32((uint3)clamp(scale * (last_sum * weights.x - first_sum * weights.z), 0.f, 31743.f)), least, largest);
  }
  BlockPlaces(texels, first, last, places);

  uint3 first_end = f32tof16(first) / 31u;
  uint3 last_end = f32tof16(last) / 31u;
  // The format has 3 bits for the first texel's place: from 8 on the block is written from its other end.
  if (places[0] > 7u) {
    const uint3 swapped = first_end;
    first_end = last_end;
    last_end = swapped;
    BlockPlaces(texels, last, first, places);
  }
  uint4 block;
  block.x = 3u | (first_end.x << 5) | (first_end.y << 15) | (first_end.z << 25);
  block.y = (first_end.z >> 7) | (last_end.x << 3) | (last_end.y << 13) | (last_end.z << 23);
  block.z = last_end.z >> 9;
  block.w = 0u;
  [unroll]
  for (uint written = 0u; written < 16u; ++written) {
    if (written < 8u) {
      block.z |= places[written] << ((written == 0u) ? 1u : written * 4u);
    } else {
      block.w |= places[written] << (written * 4u - 32u);
    }
  }
  cube_blocks[id] = block;
}

// A texel's importance: the mean of luminance and average of 4 x 4 directions of its square [NV: RTXPT
// Rtxpt\Lighting\Distant\EnvMapImportanceSamplingBaker.hlsl:16 (16 a texel), :70-85], env_map here the RGBA16F cube, not
// yet compressed [NV: EnvMapBaker.cpp:680]. [OURS: no radiance map beside it: only RTXPT's environment quads (NEE-AT) read
// that one, and the helper has none.]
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
