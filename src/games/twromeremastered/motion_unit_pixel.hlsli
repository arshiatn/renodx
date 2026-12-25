/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The pixel shader of a soldiers' draw in the prepass, in place of the game's (unit_motion.hpp): its cut-out, test by test, so the
// depth is the game's to the last pixel, then the motion [NV: Donut gbuffer_ps.hlsl:68-86, the alpha test and the motion in the draw
// that lays the depth down]. MOTION_VARIANTS 1: the meshes with a choice of heads and shields.
#include "./motion_pixel.hlsli"

Texture2D<float4> t_colour : register(t0);
#if MOTION_VARIANTS
Texture2D<float4> t_shields : register(t6);
#endif
Texture2D<float4> t_noise : register(t7);
StructuredBuffer<LookRecord> t_records : register(t11);
SamplerState s_colour : register(s4);

uint2 main(SoldierPixel pixel) : SV_Target0
{
  // Two detail levels fade into each other through 64 x 64 pixels of noise, one over 0, the other under it. 1: whole.
  const float shown = float(t_records[pixel.row].part.x & 0xFFFFu) * asfloat(0x38000080u) + -1.f;  // 2 / 65535
  if (shown < 1.f) {
    const float noise = t_noise.Load(int3(uint2(pixel.moved.position.xy) & 63u, 0)).x;
    if (shown < sign(shown) * noise || shown == 0.f) discard;
  }
#if MOTION_VARIANTS
  const float kind = -pixel.texcoord.y + 1.f;
  if (!(kind >= 2.f && kind < 4.f)) {
    [branch]
    if (kind >= 4.f && kind < 6.f) {
      if (t_shields.Sample(s_colour, pixel.texcoord * float2(asfloat(0x3D638E2Au), 0.5f) + float2(0.f, 2.f)).w < 0.5f) discard;  // 1 / 18
    } else {
      if (0.5f >= t_colour.Sample(s_colour, pixel.texcoord).w) discard;
    }
  }
#else
  if (0.5f >= t_colour.Sample(s_colour, pixel.texcoord).w) discard;
#endif
  return MotionOf(pixel.moved);
}
