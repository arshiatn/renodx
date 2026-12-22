/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The late surfaces' sunlight put on (late_light.hpp's resolve): the light buffer holds them fully lit, `dark` in full shadow, and
// the sun enters their shaders as light = A + visibility x B, so
//   light = dark x (1 - visibility) + lit x visibility, blended into the light buffer (ONE, SRC1_COLOR).
// While the game blends at the light its layers were each rounded down as they were stored, lit and dark: the mix is then written
// whole, from a copy of the light, as the nearest of the format's codes [OURS: rounded down once more, two layers were 3 codes off].
// One visibility on the whole of the sun's light, as NVIDIA's (RTXPT PathTracerNEE.hlsli:200-206, Remix
// integrator_direct.slangh:234-237).
#include "./late_light.hlsli"

Texture2D<float3> lit : register(t47);              // the light buffer, while the game blends at it
Texture2D<float> bed_occlusion : register(t48);     // what the game's draw reads at t49 and t50 without the late light
Texture2D<float4> bed_tint : register(t49);
Texture2D<float4> surfaces : register(t50);         // xyz the triangle's normal, w 1: a late surface was drawn here
Texture2D<float> late_depth : register(t51);        // the late surface's
Texture2D<float> scene_depth : register(t52);       // the game's depth now
Texture2D<float3> dark : register(t53);             // the late surfaces in full shadow; +INF where none is
Texture2D<float> late_visibility : register(t54);   // the sun that arrives (1: all)
Texture2D<float4> late_tint : register(t55);        // rgb 1 - the light's colour filter, a 1: traced in this frame

void main(float4 position : SV_Position, out float4 shadowed : SV_Target0, out float4 lit_share : SV_Target1)
{
  const int3 pixel = int3(position.xy, 0);
  const float drawn = surfaces.Load(pixel).w;
  const float3 shadow = dark.Load(pixel);
  // The format's largest finite red is 65024. While the game blends, `dark` began as the light buffer: `drawn` alone tells.
  const bool none = (blended != 0u) ? (drawn <= 0.f) : (shadow.r > 65100.f);
  if (none) discard;
  // A solid thing drawn over the late surface keeps its light: more than 2 steps of the 24-bit depth away.
  if (drawn > 0.f && abs(scene_depth.Load(pixel) - late_depth.Load(pixel)) > 2.f / 16777216.f) discard;
  const float4 tint = late_tint.Load(pixel);
  float3 visibility;
  if (drawn > 0.f && tint.a > 0.5f) {
    visibility = late_visibility.Load(pixel) * (1.f - tint.rgb);
  } else {
    // No answer: the bed's shadow, on the whole light, for this frame alone.
    visibility = (1.f - bed_occlusion.Load(pixel)) * (1.f - bed_tint.Load(pixel).rgb);
  }
  shadowed = float4((1.f - visibility) * shadow, 0.f);
  lit_share = float4(visibility, 0.f);
  if (blended != 0u) {
    // 6, 6 and 5 bits of mantissa.
    const float3 mixed = shadowed.rgb + (visibility * lit.Load(pixel));
    const float3 half_code = asfloat(asuint(mixed) & 0x7F800000u) * float3(1.f / 128.f, 1.f / 128.f, 1.f / 64.f);
    shadowed = float4(asfloat(asuint(mixed + half_code) & uint3(0xFFFE0000u, 0xFFFE0000u, 0xFFFC0000u)), 0.f);
    lit_share = 0.f;
  }
}
