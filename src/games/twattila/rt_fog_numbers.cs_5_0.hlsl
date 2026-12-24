/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's Fog in Reflections and its real torches: before the game's battle fog draw (A6A0F887) its own numbers (its pixel
// stage's lighting and fog buffers, bound here at b0 and b1) into the sun texture's texels 10 to 12 for the helper's rays of
// the next frame (rt_battle_fog.hlsli). battlefog00's own terms, worked out once instead of at every ray. Texel 13: the fog's own
// colour without the sun (Ray Reconstruction's guides through the fog). The one place these numbers are worked out: every
// other reader of the game's fog takes them from the texels, and asks the mark in texel 12's w, never their age.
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
  sun[uint2(BATTLE_FOG_TEXEL, 0)] = float4(g_volume_fog_colour * lighting[1].rgb * (1.5f * sun_height * exposure),
                                           g_fog_height_top - g_fog_height_bottom);
  // (The game divides by 0 at strength 1; every strength below it is over the 1e-6. From a way of 0.1 mm on the same fog, and no
  // infinite number, which a reader's compiler may take for impossible.)
  sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)] = float4(g_fog_height_strength, 1.f / max(1000.f * (1.f - saturate(g_fog_distance_strength)), 1e-6f),
                                                (1.f - saturate(g_fog_distance_start)) * 8.f - 4.f, g_fog_distance_scale);
  sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)] = float4(1.f / max(0.00100000005f, g_fog_clear_distance), g_fog_colour_blend, fog_strength,
                                                BATTLE_FOG_MARK);
  sun[uint2(BATTLE_FOG_TEXEL + 3u, 0)] = float4(g_volume_fog_colour, 0.f);
}
