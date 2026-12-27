/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Bakes the paths' environment map (rt_env.hlsli, R-2383): for Game's Look from the game's ambient cube, the sun texture's
// texels 3-8 (rt_sun.cs_5_0.hlsl: +x, -x, +y, -y, +z, -z), for NVIDIA's from the game's own HDR sky cube, as its reflection
// pass reads it, through the game's fog (R-3362). The method is RTXPT 1.9.0's, written new here (the licence of RTXPT's own
// files does not allow a copy; bc6u_compress.hlsl is MIT). The passes, in order, a UAV barrier after each dispatch:
//   PictureHashMain    the sky cube's side / 8, up, squared, x 6    NVIDIA's sky alone: the picture's sum; x 12 with the fog (its cube too)
//   FitMain            1 group                                      the map as a formula, and whether anything changed
//   BaseMain           MIP 1's side / 8, squared, x 6               MIP 0 at each texel's centre, and MIP 1; NVIDIA's: PictureMain
//   MipMain            each further MIP: its side / 8, up, squared, x 6
//   bc6u_compress.hlsl each MIP: its side / 32, up, squared, x 6    BC6U blocks, then copied into the map the rays read
//   ImportanceMain     ENV_IMPORTANCE_SIZE / 16, squared            RTXPT's importance map, from the RGBA16F cube
//   ImportanceMipMain  each further MIP: its side / 8, up, squared, down to 1 x 1
//   PictureFitMain     1 group, NVIDIA's sky alone                   the light of the places that send no ray, from the baked cube
// bc6u_compress.hlsl is RTXPT's own BC6UCompress.hlsl, not a line changed (Krzysztof Narkowicz's GPURealTimeBC6H, MIT, the
// licence at its top), built as its default, "Fast": QUALITY 0 [NV: RTXPT Rtxpt\Lighting\Distant\EnvMapBaker.h:201,
// EnvMapBaker.cpp:168-187, :642-677]. t0 the RGBA16F MIP, u0 the blocks (R32G32B32A32_UINT), s0 a point sampler: a root
// signature of its own. It stores an end colour as its half's bits over 31, rounded down, which reads back as 31 times that +
// 15: up to 1.5 % off, a half's step more where a block has one colour.
// RTXPT bakes again when its source changed; it compares on the CPU and else dispatches nothing [NV: EnvMapBaker.cpp:478-508].
// [OURS: the helper gets the game's six colours in rt_sun's texture alone, on the GPU, so FitMain compares them and writes a
// D3D12 predicate, and the host puts the passes after it, the copies too, under SetPredication(env_fit, 0, EQUAL_ZERO): the
// same picture, but an idle frame costs FitMain and the barriers. The CPU's way is open when that cost is measured: the add-on
// follows a light draw's constants there for Rome II, rt_scene.hpp's OnMapLightConstants.] [OURS OP-176: the sky cube too is
// asked by the card, by a sum over its texels: the game says nowhere when it draws it again, and the add-on's copy count moves
// with every frame, so that count would bake in each of them.] A dispatch past a small MIP's edge
// writes outside the texture, which D3D12 drops.
// Build (build.ps1): dxc -T cs_6_5 -E <pass> -Fh rt_env_<pass>.h -Vn RT_ENV_<PASS>; the blocks: -E CSMain -D QUALITY=0.
Texture2D<float4> sun : register(t2);  // rt_scene.hlsli's
TextureCube<float4> environment : register(t19);          // rt_path.hlsli's: the game's sky cube, linear light in world axes; a: the bare sky's share
Texture2DArray<float4> environment_faces : register(t20);  // the same, texel by texel, and behind it `fog_sky`'s faces where it is there
TextureCubeArray<float3> fog_sky : register(t34);          // rt_path.hlsli's: the cube the game's fog reads, the bare sky; null: none sent
SamplerState alpha_sampler : register(s0);
#include "./rt_env.hlsli"
#include "../rt_battle_fog.hlsli"
#include "../rt_leg_fog.hlsli"  // LEG_FOG_TEXEL

RWStructuredBuffer<EnvFit> fit_out : register(u0);  // env_fit, for FitMain, PictureHashMain and PictureFitMain
RWTexture2DArray<float4> cube_finer : register(u1);
RWTexture2DArray<float4> cube_coarser : register(u2);
RWTexture2D<float> importance_finer : register(u3);
RWTexture2D<float> importance_coarser : register(u4);

cbuffer Bake : register(b0) {
  uint bake_form;   // the asked ENV_FORM_*
  uint bake_fresh;  // 1: the maps were just made and hold nothing
  uint bake_fog;    // 1: NVIDIA's sky through the game's fog; only with `fog_sky` there
};

// pcg4d (Jarzynski and Olano 2020, "Hash Functions for GPU Rendering", as rt_scene.hlsli's), its first two words.
uint2 PictureMix(uint4 value) {
  value = value * 1664525u + 1013904223u;
  value.x += value.y * value.w;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value.w += value.y * value.z;
  value ^= value >> 16u;
  value.x += value.y * value.w;
  value.y += value.z * value.x;
  return value.xy;
}

// The sky cube's sum for FitMain: PictureMix of each texel's colour and place, two 32-bit words added over the whole cube. The place: else
// two texels that changed places would give the same sum. The fourth channel, how much of the bare sky is seen, is read with the fog alone.
[numthreads(8, 8, 1)]
void PictureHashMain(uint3 id : SV_DispatchThreadID) {
  uint side;
  uint height;
  uint faces;
  environment_faces.GetDimensions(side, height, faces);
  uint2 sum = 0u;
  if (all(id.xy < side)) {
    const float4 light = environment_faces[id];
    uint4 value = uint4(asuint(light.rgb), id.x + side * (id.y + side * id.z));
    if (bake_fog != 0u) value.w += asuint(light.a) * 2654435769u;
    sum = PictureMix(value);
  }
  sum = WaveActiveSum(sum);
  if (WaveIsFirstLane()) {
    InterlockedAdd(fit_out[0].picture.x, sum.x);
    InterlockedAdd(fit_out[0].picture.y, sum.y);
  }
}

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
// [OURS: the fit, for Game's Look alone: the game lights its surfaces with six colours, and that look is kept. RTXPT bakes the
// HDR sky the scene shows; for NVIDIA's the source is the game's own sky cube (rt_env.hlsli, R-2547), not this fit. The six
// colours as they are would do too, with EnvReceiver above them, but its factor then lies further from 1 (night1's mean
// distance 0.31, here 0.23; day1 0.15, 0.07), so a surface that sees a part of the sky would get its colour further off.]
// Written as differences from +y / -y's mean: a cube of one colour gives that colour to the bit.
[numthreads(1, 1, 1)]
void FitMain() {
  // Without the game's cube there is no map either. Its first side's w, not 0 with one, then makes the next sky a change.
  const uint form = (sun[uint2(3u, 0u)].w != 0.f) ? bake_form : 0u;
  bool changed = bake_fresh != 0u || fit_out[0].form != form;  // another form is another map
  fit_out[0].form = form;
  fit_out[0].scale = (form == ENV_FORM_GAME_LOOK) ? sun[uint2(4u, 0u)].w : 1.f;
  if (form == 0u) {
    fit_out[0].changed = 0u;
    fit_out[0].cube[0] = 0.f;
    fit_out[0].picture = 0u;  // else the sums of such frames add up and the next sky bakes twice
    return;
  }
  if (form == ENV_FORM_NVIDIA) {
    // The picture's sum against the baked one's; the numbers come from the baked map (PictureFitMain). The host asks this form with a
    // picture alone.
    uint2 seen = fit_out[0].picture.xy;
    if (bake_fog != 0u) {
      // What FirstMips reads of the fog beside its cube: the mark of Warhammer III's form and the game's numbers, bits, in their order.
      seen = PictureMix(uint4(seen, asuint(sun[uint2(LEG_FOG_TEXEL, 0u)].w), 1u));
      [unroll]
      for (uint texel = 0u; texel < 3u; ++texel) {
        seen = PictureMix(asuint(sun[uint2(BATTLE_FOG_TEXEL + texel, 0u)]) ^ uint4(seen, 0u, 0u));
      }
    }
    if (any(seen != fit_out[0].picture.zw)) changed = true;
    fit_out[0].picture = uint4(0u, 0u, seen);
    fit_out[0].changed = uint2(changed ? 1u : 0u, 0u);
    return;
  }

  float4 cube[6];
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
    fit_out[0].crossed[row] = 0.f;
  }
  [unroll]
  for (uint texel = 0u; texel < 6u; ++texel) fit_out[0].cube[texel] = cube[texel];
}

// NVIDIA's sky for the places that send no ray (EnvPlane): the map's part up to degree 2, all nine numbers of it, from 1,024 directions of
// a Fibonacci sphere at MIP 5 (32 x 32 a face) [NV: RTXPT 1.9.0 Rtxpt\Shaders\Libraries\LightsBaker\CubemapProcessing.hlsl:164-182,
// :211-247 ConvolveIrradianceCS; the number: Rtxpt\Lighting\Distant\EnvMapBaker.cpp:896; the directions: Rtxpt\Shaders\PathTracer\
// Utils\Geometry.hlsli:57-70]. RTXPT gives that light to a screen-space reflection's hit (Rtxpt\Shaders\IntroSample\SSRPasses.hlsl:597)
// and to a pixel without traced light (DeferredLightingCombine.hlsl:58); a traced ray's hit there sends one more ray to the sky instead
// (IntroHitLighting.hlsli:134-144). Here such a hit asks last frame's own traced sky first (rt_path.hlsli ScreenSky), then this, as RTXGI-DDGI
// adds the irradiance by the hit's normal (ProbeTraceRGS.hlsl:199). Its sums, written new as the map's own terms (15 / 4 of a mean of
// light x y = 1 / 4 of 15 times it). One thread adds them: RTXPT's wave sums are right with 32 lanes a wave alone (its :225).
// After the bake, outside its predicate: the pass asks `changed` itself, so an unchanged map keeps its numbers.
[numthreads(1, 1, 1)]
void PictureFitMain() {
  if (fit_out[0].changed.x == 0u) return;
  static const uint DIRECTIONS = 1024u;
  float3 base = 0.f;
  float3 linear_part[3] = {base, base, base};
  float3 quadratic[3] = {base, base, base};
  float3 crossed[3] = {base, base, base};
  [loop]
  for (uint index = 0u; index < DIRECTIONS; ++index) {
    const float height = 1.f - 2.f * (float(index) / (DIRECTIONS - 1u));
    const float around = sqrt(max(1.f - height * height, 0.f));
    const float angle = 6.28318531f * frac(1.61803399f * index);
    const float3 way = float3(cos(angle) * around, sin(angle) * around, height);
    const float3 light = env_map.SampleLevel(alpha_sampler, way, 5.f).rgb;
    base += light;
    [unroll]
    for (uint axis = 0u; axis < 3u; ++axis) {
      linear_part[axis] += light * way[axis];
      quadratic[axis] += light * (way[axis] * way[axis] - 0.333333333f);
      crossed[axis] += light * (way[axis] * way[(axis + 1u) % 3u]);
    }
  }
  fit_out[0].base = float4(base / DIRECTIONS, 1.f);
  [unroll]
  for (uint row = 0u; row < 3u; ++row) {
    fit_out[0].linear_part[row] = float4(linear_part[row] * (3.f / DIRECTIONS), 0.f);
    fit_out[0].quadratic[row] = float4(quadratic[row] * (7.5f / DIRECTIONS), 0.f);
    fit_out[0].crossed[row] = float4(crossed[row] * (15.f / DIRECTIONS), 0.f);
  }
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

// Both MIPs' texels are stored as they are, within 0 and fp16's largest in MIP 0 [NV: RTXPT
// Rtxpt\Lighting\Distant\EnvMapBaker.hlsl:162-166, :230-247, :293]: a typed store must round toward zero (D3D11.3 3.2.2), so the
// eighth MIP lies up to 0.21 % below the first (12 cubes, RTX 5090), a fraction of BC6U's own step.
// `from_picture`: MIP 0 is the game's sky cube read by the texel's direction with the linear sampler, as it is [NV: RTXPT
// EnvMapBaker.hlsl:72-81], in world axes. [OURS OP-461: a direction under the horizon takes the horizon's colour there, as the
// game's own reflection pass reads the cube (rt_path.hlsli SkyThroughFog): its straight-down face is one flat colour, its
// brightest, which the game never shows. RTXPT's files hold a whole sphere.]
// With the game's fog over the bare sky, its own light in it, as RTXPT's map holds its air's scattering and what it lets through [NV:
// EnvMapBaker.hlsl:150-158], from one fixed eye as hers [NV: SampleProceduralSky.hlsli:244, :282]: the way alone, from height 0 out to the far
// plane. A start 200 m higher changes the light on open ground by at most 0.05 % in 90 % of the game's 481 weathers, 1.3 % in the worst.
void FirstMips(uint3 id, bool from_picture) {
  uint side;
  uint height;
  uint faces;
  cube_finer.GetDimensions(side, height, faces);
  const float4 angles = TexelAngles(id.xy * 2u, side);
  // Warhammer III's mark first, as rt_path.hlsli FogBetween asks it.
  const bool fogged = bake_fog != 0u && sun[uint2(LEG_FOG_TEXEL, 0u)].w == 0.f && sun[uint2(BATTLE_FOG_TEXEL + 2u, 0u)].w == BATTLE_FOG_MARK;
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
    if (from_picture) {
      const float3 upward = float3(direction.x, max(direction.y, 0.f), direction.z);
      const float4 sky = environment.SampleLevel(alpha_sampler, upward, 0.f);
      light = sky.rgb;
      if (fogged && sky.a > 0.f) {
        const float4 way = BattleFogOnWay(sun[uint2(BATTLE_FOG_TEXEL, 0u)], sun[uint2(BATTLE_FOG_TEXEL + 1u, 0u)], sun[uint2(BATTLE_FOG_TEXEL + 2u, 0u)], 0.f, 0.f,
                                          direction * SKY_FOG_DISTANCE, fog_sky, alpha_sampler);
        light = BATTLE_SKY_OF(sky, way.rgb, way.www, fog_sky.SampleLevel(alpha_sampler, float4(upward, 0.f), 0.f));
      }
    } else {
      [unroll]
      for (uint axis = 0u; axis < 3u; ++axis) {
        light += (env_fit[0].linear_part[axis].rgb + env_fit[0].quadratic[axis].rgb * direction[axis]) * direction[axis];
      }
    }
    light = clamp(light, 0.f, 65504.f);
    cube_finer[uint3(texel, id.z)] = float4(light, 1.f);
    sum += light * angles[child];
  }
  cube_coarser[id] = float4(sum / (angles.x + angles.y + angles.z + angles.w), 1.f);
}

[numthreads(8, 8, 1)]
void BaseMain(uint3 id : SV_DispatchThreadID) {
  FirstMips(id, false);
}

[numthreads(8, 8, 1)]
void PictureMain(uint3 id : SV_DispatchThreadID) {
  FirstMips(id, true);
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
  cube_coarser[id] = float4(sum / (angles.x + angles.y + angles.z + angles.w), 1.f);
}

// A texel's importance: the mean of luminance and average of 4 x 4 directions of its square [NV: RTXPT
// Rtxpt\Lighting\Distant\EnvMapImportanceSamplingBaker.hlsl:16 (16 a texel), :70-85], env_map here the RGBA16F cube, not
// yet compressed [NV: EnvMapBaker.cpp:680]. [OURS: no radiance map beside it: only RTXPT's environment quads (NEE-AT) read
// that one, and the helper has none yet; with them it comes back.]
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
