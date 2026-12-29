// Attila's sprite soldiers (the game's imposter.hlsl vs30_main, 0x1B9E7692) with their world position and UV for ray
// tracing's stream output (rt_core.hpp, SceneShader::sun_facing): the card turned to the sun instead of the camera, with the
// picture and the width he has from there, so its shadow keeps its shape and does not swing with the view. t0: rt_sun, its first
// texel the direction toward the sun.
#define RT_CAPTURE_UV_NEAREST
#include "./rt_capture.hlsli"
#include "./rt_capture_imposter_picture.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
}

Texture2D<float4> t_rt_sun : register(t0);

void main(
  float4 v0 : POSITION0,
  float4 v1 : POSITION1,
  float4 v2 : POSITION2,
  float4 v3 : TEXCOORD0,
  float4 v4 : TEXCOORD1,
  float4 v5 : TEXCOORD2,
  float2 v6 : TEXCOORD3,
  out float4 position : SV_Position0,
  out float4 world_uv : TEXCOORD0
#if defined(RT_CAPTURE_VALUES)
  , out RtValues rt_values
#endif
)
{
  const float3 toward_sun = t_rt_sun.Load(int3(0, 0, 0)).xyz;
  const float across = length(toward_sun.xz);
  const float2 toward = (across > 1e-3f) ? toward_sun.xz / across : float2(0.f, -1.f);
  const float3 right = float3(-toward.y, 0.f, toward.x);
  const float turn = RtSpriteTurn(v1.z, toward);

  // The game's card (standing, or flat on the ground with v1.w below 0), its right vector replaced, its width the sun's (v3.x for v2.z).
  float3 standing = right * v3.x + v0.xyz;
  standing.y += v3.w;
  const float3 flat_card = right * v3.y + float3(standing.x, standing.y - v3.z, standing.z);
  const bool stands = v1.w >= 0.f;
  float3 world = stands ? standing : flat_card;
#if !defined(RT_CAPTURE_NO_FALLEN_BIT)  // a game whose cards are the sun's alone
  // dlaa_bridge.h RT_STANDING_CARDS: bit 0 of x says that he lies.
  world.x = asfloat((asuint(world.x) & ~1u) | (stands ? 0u : 1u));
#endif

  // The game's UV, of the picture the sun sees (for v0.w, the camera's).
  float4 r0, r1;
  r0.x = 1.f;
  r0.y = -v6.y;
  r0.z = -floor(turn) * v6.x + v1.x;
  r1.x = v6.x * v1.w;
  r1.x = -r1.x * 8.f + r0.z;
  r0.z = -v6.x * 0.99000001f + r1.x;
  r1.z = floor(-r0.z);
  const bool wraps = r0.z < 0.f;
  r1.z = 1.f + r1.z;
  r1.y = v1.y;
  r0.xy = r0.xy * r1.zz + r1.xy;
  r0.xy = wraps ? r0.xy : r1.xy;
  r1.xy = v6.xy * v2.xy;
  r0.xy = -r1.xy * float2(0.980000019f, 0.99000001f) + r0.xy;
  r0.y = v3.z + r0.y;
  r0.z = v6.y + r0.y;
  const float2 flat_uv = float2(r1.x * 0.980000019f + v1.x, -r1.y * 0.99000001f + v1.y);
  const float2 uv = stands ? r0.xz : flat_uv;

  world_uv = RtWorldUv(world, uv);
#if !defined(RT_CAPTURE_NO_FALLEN_BIT)
  // dlaa_bridge.h RT_STANDING_CARDS: the UVs of the corners B (1, 1) and D (0, 0) are A's and C's again, so these two carry what a ray from
  // another side needs. RtSpriteWidth's `deeper` out of the camera's width and the sun's: known where one is a front's and the other a side's, or
  // one of the two and the other one between. Where the sun stands on the very edge between two pictures the game's width is the next one's:
  // 0.41 comes out and is refused, or, with a front and a side, 0.17 as for the deepest body the game has, which can't be told apart (4 of
  // 19,470 men; up to 0.41 too wide).
  const uint drawn = uint(v0.w);
  const uint sunlit = uint(turn);
  const float drawn_half = abs(v2.z) * (((drawn & 1u) != 0u) ? 0.70710678f : 1.f);
  const float sunlit_half = abs(v3.x) * (((sunlit & 1u) != 0u) ? 0.70710678f : 1.f);
  const float drawn_side = RtSpriteSide(drawn);
  const float sunlit_side = RtSpriteSide(sunlit);
  float deeper = (drawn_side != sunlit_side) ? (drawn_half - sunlit_half) / (drawn_side * sunlit_half - sunlit_side * drawn_half) : 0.f;
  deeper = (abs(deeper) < 0.3f) ? deeper : 0.f;
  if (v2.x == v2.y)
  {
    // The turn's 13 bits under a set one: never a NaN's bits nor a denormal's, which a float's way to the helper may change.
    world_uv.w = asfloat((v2.x > 0.5f) ? (RtHalfBits(v6.x) | (RtHalfBits(v6.y) << 16))
                                       : (RtHalfBits(deeper) | ((0x2000u | uint(turn * 1024.f)) << 16)));
  }
#endif
#if defined(RT_CAPTURE_VALUES)
  rt_values.low = uint4(asuint(uv), asuint(v4.xy));
  rt_values.high = uint4(asuint(v4.zw), asuint(v5.xy));
#endif
  position = 0.f;
}
