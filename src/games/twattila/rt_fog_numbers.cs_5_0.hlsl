/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's Fog on Reflected and Bounced Light and its real torches: before the game's battle fog draw (A6A0F887) its own numbers (its pixel
// stage's lighting and fog buffers, bound here at b0 and b1) into the sun texture's texels 10 to 12 for the helper's rays of
// the next frame (rt_battle_fog.hlsli), and into a texture of battle_fog.hpp's for the screen's reflections. battlefog00's own terms,
// worked out once instead of at every ray. Texel 13: the fog's own colour without the sun (Ray Reconstruction's guides through the fog). A reader without the game's
// constants takes them from the texels, and asks the mark in texel 12's w, never their age.
#include "./rt_battle_fog.hlsli"

cbuffer lighting_VS_PS : register(b0)
{
  float4 lighting[12];  // c0.yzw sun_direction, c1 sun_colour, c11.x g_hdr_on
}

cbuffer fog_VS_PS : register(b1)
{
  float3 g_volume_fog_colour : packoffset(c0);
  float g_fog_distance_start : packoffset(c0.w);
  float g_fog_distance_strength : packoffset(c1);
  float g_fog_distance_scale : packoffset(c1.y);
  float g_fog_height_bottom : packoffset(c1.z);
  float g_fog_height_top : packoffset(c1.w);
  float g_fog_height_strength : packoffset(c2);
  float g_fog_colour_blend : packoffset(c2.y);
  float g_fog_clear_distance : packoffset(c2.z);
}

cbuffer rt_fog_numbers : register(b2)
{
  float fog_strength;  // the add-on's Fog Strength, as battlefog00 takes it
}

RWTexture2D<float4> sun : register(u0);

[numthreads(1, 1, 1)]
void main()
{
  const float sun_height = abs(lighting[0].z);  // sun_direction.y
  const float exposure = (lighting[11].x > 0.f) ? 0.00400000019f : 1.f;
  float4 a, b, c;
  BattleFogNumbers(g_fog_distance_start, g_fog_distance_strength, g_fog_distance_scale, g_fog_height_bottom, g_fog_height_top, g_fog_height_strength,
                   g_fog_colour_blend, g_fog_clear_distance, fog_strength, a, b, c);
  sun[uint2(BATTLE_FOG_TEXEL, 0)] = float4(g_volume_fog_colour * lighting[1].rgb * (1.5f * sun_height * exposure), a.w);
  sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)] = b;
  sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)] = c;
  sun[uint2(BATTLE_FOG_TEXEL + 3u, 0)] = float4(g_volume_fog_colour, 0.f);
}
