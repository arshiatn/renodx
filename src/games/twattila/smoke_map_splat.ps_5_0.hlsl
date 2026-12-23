/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp): what a puff lets through, multiplied into its slice (the other slice of the
// layer and all beside the disk stay as they are).
float2 main(float4 position : SV_Position, float2 disk : TEXCOORD0, nointerpolation float opacity : TEXCOORD1,
            nointerpolation uint channel : TEXCOORD2) : SV_Target
{
  if (channel == 2u) return 0.f;
  const float across = length(disk);
  if (across >= 1.f) discard;
  // A round fall-off as a sprite without its picture has in NVIDIA's smokeParticles sample; its two numbers are the mean of
  // the game's smoke and dust pictures [OURS OP-228, kept: until the picture itself is read (R-2553)].
  const float through = 1.f - opacity * 0.7f * (1.f - smoothstep(0.f, 0.75f, across));
  return (channel == 0u) ? float2(through, 1.f) : float2(1.f, through);
}
