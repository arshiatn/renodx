/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The late surfaces' sunlight put on (late_light.hpp's resolve): the light buffer holds them fully lit, `dark` in full shadow, and
// the sun enters their shaders as light = A + visibility x B, so
//   light = dark x (1 - visibility) + lit x visibility,
// written whole from a copy of the light, as NVIDIA writes a see-through surface's colour (RTXDI GlassPass.hlsl:300-312).
// [OURS, ATN 12-17 (R-970)] The game's light has 11 and 10 bits a channel where NVIDIA's has 16 (RTXDI RenderTargets.cpp:235-236),
// and every store into it cuts (D3D11_3_FunctionalSpec.htm:617). So each of the two pictures gets half of its own last step back, as
// rt_di_shade.hlsl's DiStore gives it before a store, and the mix is cut once, as the game's own draw is: at most 1 code from one
// draw (measured: blended, 1 pixel of 8,294,400 at 2). Half a step of the mix in its place was 2 codes off: a bright lit water's
// steps are wider than those of its shaded mix.
// One visibility on the whole of the sun's light, as NVIDIA's (RTXPT PathTracerNEE.hlsli:200-216, Remix
// integrator_direct.slangh:234-237).
#include "./late_light.hlsli"

Texture2D<float3> lit : register(t47);              // the light buffer
Texture2D<float> bed_occlusion : register(t48);     // what the game's draw reads at t49 and t50 without the late light
Texture2D<float4> bed_tint : register(t49);
Texture2D<float4> surfaces : register(t50);         // xyz the triangle's normal, w 1: a late surface was drawn here
Texture2D<float> late_depth : register(t51);        // the late surface's
Texture2D<float> scene_depth : register(t52);       // the game's depth now
Texture2D<float3> dark : register(t53);             // the late surfaces in full shadow; +INF where none is
Texture2D<float> late_visibility : register(t54);   // the sun that arrives (1: all)
Texture2D<float4> late_tint : register(t55);        // rgb 1 - the light's colour filter, a 1: traced in this frame
Texture2D<float> late_smoke : register(t56);        // 1 - what the smoke's shadow map lets through (unbound, 0: the rays bring the smoke)

float4 main(float4 position : SV_Position) : SV_Target0
{
  const int3 pixel = int3(position.xy, 0);
  const float drawn = surfaces.Load(pixel).w;
  const float3 shadow = dark.Load(pixel);
  // Only the clear's +INF is above 65504: a store ends at its format's largest finite number (D3D11_3_FunctionalSpec.htm 3.2.2; red
  // 65024 in 11 bits, 65504 in 16). While the game blends, `dark` began as the light: `drawn` alone tells; so it does a solid thing.
  const bool none = ((late_flags & (LATE_BLENDED | LATE_SOLID)) != 0u) ? (drawn <= 0.f) : (shadow.r > 65504.f);
  if (none) discard;
  // A solid thing drawn over the late surface keeps its light: more than 2 steps of the 24-bit depth away.
  if (drawn > 0.f && abs(scene_depth.Load(pixel) - late_depth.Load(pixel)) > 2.f / 16777216.f) discard;
  const float4 tint = late_tint.Load(pixel);
  float3 visibility;
  if (drawn > 0.f && tint.a > 0.5f) {
    visibility = late_visibility.Load(pixel) * (1.f - tint.rgb);
    visibility *= 1.f - late_smoke.Load(pixel);
  } else {
    // No answer: a solid thing as the game drew it, water with the bed's shadow on the whole light, for this frame alone.
    if ((late_flags & LATE_SOLID) != 0u) discard;
    visibility = (1.f - bed_occlusion.Load(pixel)) * (1.f - bed_tint.Load(pixel).rgb);
  }
  const float3 light = lit.Load(pixel);
  const float3 mixed = ((1.f - visibility) * shadow) + (visibility * light);
  if ((late_flags & LATE_HALF_STEPS) == 0u) return float4(mixed, 0.f);  // 10 bits of mantissa, as NVIDIA's; the alpha is not written
  // 6, 6 and 5 bits of mantissa; under 2^-14, both formats' smallest normal, the codes lie as far apart as at it.
  const float3 shadow_exponent = asfloat(asuint(max(shadow, 6.103515625e-5f)) & 0x7F800000u);
  const float3 light_exponent = asfloat(asuint(max(light, 6.103515625e-5f)) & 0x7F800000u);
  const float3 half_code = (((1.f - visibility) * shadow_exponent) + (visibility * light_exponent)) * float3(1.f / 128.f, 1.f / 128.f, 1.f / 64.f);
  return float4(mixed + half_code, 0.f);
}
