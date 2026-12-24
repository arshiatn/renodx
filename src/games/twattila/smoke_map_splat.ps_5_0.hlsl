/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): what a puff lets through between the edges of a layer's two slices, multiplied
// into them: over all of its layers the whole of it. Its shade grows evenly along the light's way through a sphere, as the rays'
// (dlaa_helper/rt_scene.hlsli SmokeTransmittance: the share of the chord ahead of a place).
#include "./smoke_map.hlsli"

float2 main(float4 position : SV_Position, float2 disk : TEXCOORD0, nointerpolation float4 puff : TEXCOORD1) : SV_Target
{
  if (puff.x <= 0.f) return 0.f;
  const float across = length(disk);
  if (across >= SMOKE_CORE) discard;
  // A round fall-off as a sprite without its picture has in NVIDIA's smokeParticles sample; its two numbers are the mean of
  // the game's smoke and dust pictures [OURS OP-228, kept: until the picture itself is read (R-2553)].
  const float opacity = puff.x * 0.7f * (1.f - smoothstep(0.f, SMOKE_CORE, across));
  const float half_chord = sqrt(1.f - across * across);
  const float3 light = 1.f - opacity * saturate((puff.yzw + half_chord) / (2.f * half_chord));
  return light.yz / light.xy;
}
