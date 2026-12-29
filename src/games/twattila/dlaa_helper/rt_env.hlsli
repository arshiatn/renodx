/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The paths' sky as one environment map (R-2383): the radiance a ray that meets nothing brings, by its direction alone,
// and its importance map for drawing directions toward it. rt_env_bake.hlsl makes both from what the game has of its sky.
// The method is RTXPT 1.9.0's, written new here (its files' licence does not allow a copy) [NV: RTXPT
// Rtxpt\Shaders\PathTracer\Lighting\EnvMap.hlsli:84-87 EvalLocal, :172-253 MIPDescentSample, :258-264 MIPDescentEvalPdf].
// The including file has rt_scene.hlsli's `sun` and `alpha_sampler` (linear, wrapping, as RTXPT's environment sampler).
//
// Sky Light has two forms, the same one in the hybrid, the unified paths, SHaRC and the reference (EnvFit::form; 0: no map, and a
// null view reads 0: rt_path.hlsli's own sky):
//   Game's Look  the map fitted to the game's six ambient colours (rt_env_bake.hlsl); a surface multiplies what its cosine rays
//                bring by EnvReceiver, its own (default).
//   NVIDIA's     every escaped ray brings EnvEval, the map as it is [NV: EnvMap.hlsli:84-87], and RTXPT's map is the sky the
//                scene shows, an HDR picture read by direction [NV: RTXPT Rtxpt\Lighting\Distant\EnvMapBaker.hlsl:72-81]: the
//                game's own sky cube, the one its reflection pass reads (R-2547, R-3362), through the game's fog as the screen shows it
//                [NV: the same EnvMapBaker.hlsl:150-158, the air is in the map]. Without that cube, and on the campaign
//                map (its cube is a picture of another place), the host asks for Game's Look.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_ENV_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_ENV_HLSLI_

// The map along w: base + linear_part . w + quadratic . (w x w) + crossed . (xy, yz, zx), a row each per colour; the quadratic's sum is 0.
struct EnvFit {
  uint2 changed;  // the bake's predicate, 64 bits: 0: the map stands
  // Written every frame, also when the map stands. Beside the map, as Falcor 2 keeps its environment light's scale in the lights'
  // buffer with the map's handles [NV: Falcor 2 slang\falcor2\render\lights\env_map_light.slang:7-13, :36, light_system.slang:9].
  uint form;    // ENV_FORM_*; 0: no map
  float scale;  // what every read of the map is multiplied by, as RTXPT's ColorMultiplier
  float4 base;
  float4 linear_part[3];
  float4 quadratic[3];
  float4 crossed[3];  // NVIDIA's sky alone: the game's six colours have none
  uint4 picture;      // NVIDIA's sky: the picture's sum in this frame (xy) and the baked one's (zw), rt_env_bake.hlsl
  float4 cube[6];     // the game's texels it was made from
};

TextureCube<float4> env_map : register(t21);      // BC6U, as RTXPT's [NV: RTXPT Rtxpt\Lighting\Distant\EnvMapBaker.h:201]
Texture2D<float> env_importance : register(t22);  // equal-area octahedral, every MIP down to 1 x 1
StructuredBuffer<EnvFit> env_fit : register(t24);  // t23: the local lights' powers

static const uint ENV_FORM_GAME_LOOK = 1u;
static const uint ENV_FORM_NVIDIA = 2u;

// [NV: RTXPT Rtxpt\Lighting\Distant\EnvMapImportanceSamplingBaker.hlsl:15 EMISB_IMPORTANCE_MAP_DIM]. rt_d3d12.hpp makes it.
static const uint ENV_IMPORTANCE_MIPS = 10u;  // below MIP 0
static const uint ENV_IMPORTANCE_SIZE = 1u << ENV_IMPORTANCE_MIPS;
// A sky sample's density over solid angle: one over the angle of a texel of the map's importance, the same for each (the square below is
// equal-area) [NV: RTXPT PolymorphicLight.hlsli:596; RTXDI FullSample PolymorphicLight.hlsli:764-765].
// [OURS OP-559: without a map too, where FullSample's is a whole sphere's: last frame's weights hold it, and the map comes and goes.]
static const float SKY_TEXEL_DENSITY = ENV_IMPORTANCE_SIZE * ENV_IMPORTANCE_SIZE / 12.5663706f;

// The MIP a path reads by the diffuse bounces behind it: from the second on two MIPs down [NV: RTXPT
// Rtxpt\Shaders\PathTracer\PathTracer.hlsli:276-277, its offset 2: Rtxpt\SampleUI.h:280].
float EnvMip(uint diffuse_bounces) {
  return (diffuse_bounces > 1u) ? 2.f : 0.f;
}

// The sky's radiance along `direction`. In the Game's Look the scale is the game's own (rt_sun.cs_5_0.hlsl: texel 4's w, 1.44
// with c11.x): it stays out of the map, as RTXPT's ColorMultiplier.
float3 EnvEval(float3 direction, float mip) {
  return env_map.SampleLevel(alpha_sampler, direction, mip).rgb * env_fit[0].scale;
}

// What a surface facing `normal` gets from the map with all of its sky open, with the scale: a cosine lobe keeps 1, 2/3 and 1/4 of
// the map's degrees (rt_env_bake.hlsl). In NVIDIA's form the light of the places that send no ray, by RTXPT's nine numbers
// (PictureFitMain) [NV: RTXPT 1.9.0 Rtxpt\Shaders\Libraries\LightsBaker\CubemapProcessing.hlsl:184-194 EvaluateSH], summed here at
// the normal; RTXPT reads the same sum from a 32 x 32 cube of it.
float3 EnvPlane(float3 normal) {
  float3 plane = env_fit[0].base.rgb;
  [unroll]
  for (uint axis = 0u; axis < 3u; ++axis) {
    plane += (env_fit[0].linear_part[axis].rgb / 1.5f + env_fit[0].quadratic[axis].rgb * (0.25f * normal[axis])) * normal[axis];
    plane += env_fit[0].crossed[axis].rgb * (0.25f * normal[axis] * normal[(axis + 1u) % 3u]);
  }
  plane *= env_fit[0].scale;
  return plane;
}

// Game's Look: what a surface facing `normal` multiplies its cosine rays' sky by, so that with all of it open it gets the
// game's ambient there, `open_sky` (rt_sky.hlsli's OpenSky(normal)): that over what the map alone brings it (EnvPlane), both
// with the game's scale. `normal` is the one the rays
// were drawn around. Never stored with a sample's light: another surface that takes the sample over has its own.
// [OURS: RTXPT has no such factor. No map alone gives the game's ambient (its squared blend has odd degrees, which a cosine
// lobe leaves nothing of), and ATN wants the look kept.] NVIDIA's form has none: 1.
float3 EnvReceiver(float3 normal, float3 open_sky) {
  if (env_fit[0].form == ENV_FORM_NVIDIA) return 1.f;
  const float3 plane = EnvPlane(normal);
  return select(plane > 0.f, open_sky / plane, 1.f);
}

// The equal-area octahedral square ([0, 1]^2, +z at its centre, -z at its corners) and the sphere (Clarberg 2008, "Fast
// Equal-Area Mapping of the (Hemi)Sphere using SIMD", sec. 2; NVIDIA's importance map uses it: EnvMap.hlsli:241, :260).
float3 EnvDirection(float2 square) {
  const float2 p = square * 2.f - 1.f;
  const float2 q = abs(p);
  const float past_diagonal = 1.f - q.x - q.y;  // below 0: the lower half
  const float radius = 1.f - abs(past_diagonal);
  const float angle = (radius > 0.f) ? ((q.y - q.x) / radius + 1.f) * 0.785398163f : 0.f;
  const float2 across = float2(cos(angle), sin(angle)) * (radius * sqrt(2.f - radius * radius));
  const float height = 1.f - radius * radius;
  return float3((p.x < 0.f) ? -across.x : across.x, (p.y < 0.f) ? -across.y : across.y, (past_diagonal < 0.f) ? -height : height);
}

float2 EnvSquare(float3 direction) {
  const float radius = sqrt(max(1.f - abs(direction.z), 0.f));
  const float along_y = radius * atan2(abs(direction.y), abs(direction.x)) * 0.636619772f;
  float2 q = float2(radius - along_y, along_y);
  if (direction.z < 0.f) q = 1.f - q.yx;
  // A component of 0 keeps the positive side: a 0 there (HLSL's sign) would move a downward direction elsewhere.
  return saturate(float2((direction.x < 0.f) ? -q.x : q.x, (direction.y < 0.f) ? -q.y : q.y) * 0.5f + 0.5f);
}

// The density over solid angle with which EnvSample draws `direction`: the importance there over its mean, over 4 pi. [OURS: 0
// under a black sky, where RTXPT divides 0 by 0 (EnvMap.hlsli:261-263).]
float EnvPdf(float3 direction) {
  const uint2 texel = min(uint2(EnvSquare(direction) * ENV_IMPORTANCE_SIZE), ENV_IMPORTANCE_SIZE - 1u);
  const float mean = env_importance.Load(uint3(0u, 0u, ENV_IMPORTANCE_MIPS));
  return (mean > 0.f) ? env_importance.Load(uint3(texel, 0u)) / (mean * 12.5663706f) : 0.f;
}

struct EnvLightSample {
  float3 direction;
  float pdf;     // over solid angle; 0: a black sky, no sample
  float3 light;  // EnvEval's, MIP 0
};

// A direction toward the sky by its importance: from the 1 x 1 MIP down, each step takes one of a texel's four children by
// their importance, first the column, then the row, and stretches the number used back to [0, 1) for the next step.
// [OURS: the even shares where there is no importance, and the number held under 1: RTXPT guards the first of its divisions
// alone and gets 0 / 0 from the others under a black sky or when a number rounds up to 1 (EnvMap.hlsli:199-226).]
EnvLightSample EnvSample(float2 random) {
  uint2 texel = 0u;
  float2 place = random;
  [loop]
  for (uint mip = ENV_IMPORTANCE_MIPS; mip-- > 0u;) {
    texel *= 2u;
    const float2 left = float2(env_importance.Load(uint3(texel, mip)), env_importance.Load(uint3(texel + uint2(0u, 1u), mip)));
    const float2 right = float2(env_importance.Load(uint3(texel + uint2(1u, 0u), mip)), env_importance.Load(uint3(texel + 1u, mip)));
    const float left_sum = left.x + left.y;
    const float sum = left_sum + right.x + right.y;
    const float left_share = (sum > 0.f) ? left_sum / sum : 0.5f;
    const bool take_right = place.x >= left_share;
    place.x = take_right ? (place.x - left_share) / (1.f - left_share) : place.x / left_share;
    const float2 column = take_right ? right : left;
    const float column_sum = column.x + column.y;
    const float upper_share = (column_sum > 0.f) ? column.x / column_sum : 0.5f;
    const bool take_lower = place.y >= upper_share;
    place.y = take_lower ? (place.y - upper_share) / (1.f - upper_share) : place.y / upper_share;
    texel += uint2(take_right ? 1u : 0u, take_lower ? 1u : 0u);
    // Under 1 again after a rounded division: 1 would take the right child of a share of 1 (0 / 0).
    place = min(place, 0.99999994f);
  }
  EnvLightSample drawn;
  drawn.direction = EnvDirection((float2(texel) + place) / ENV_IMPORTANCE_SIZE);
  // Asked for the direction, as RTXPT's ReSTIR DI does [NV: Rtxpt\Shaders\IntroSample\IntroReSTIRDIEnvLight.hlsli:52,
  // IntroReSTIRDICommon.hlsli:216-218]: on a texel's border fp32 puts one draw in 500 into the next texel. The density its
  // sampler returns, the drawn texel's own, is there compared with 0 alone.
  drawn.pdf = EnvPdf(drawn.direction);
  drawn.light = EnvEval(drawn.direction, 0.f);
  return drawn;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_ENV_HLSLI_
