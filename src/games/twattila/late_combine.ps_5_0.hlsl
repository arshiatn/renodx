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
// A solid thing's bounce (R-3372) as the ground's (light_bounce_apply.hlsli) [NV: RTXPT DeferredLightingCombine.hlsl:47-68, :146]: its
// diffuse colour without the metal's share x the light the rays bring x the setting's strength, with the thing's own fog in front.
// Without RTXPT's energy term (:93-102), as the ground and for its reason (light_bounce_composite.cs_5_0.hlsl).
// Its reflection, the Fresnel in it, is added as it comes [NV: DeferredLightingCombine.hlsl:146], under the same fog; so are its torches, which
// the game does not put on it and no occlusion darkens, as on the ground (rt_di_composite.ps_5_0.hlsl).
#include "./late_light.hlsli"
#include "./forward_surface.hlsli"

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
Texture2D<uint4> drawn_material : register(t57);    // forward_surface.hlsli's two
Texture2D<uint2> drawn_depth : register(t58);
Texture2D<float4> late_bounce : register(t59);      // rgb the light the rays bring, w above 0: traced in this frame
Texture2D<float4> sun : register(t60);              // rt_sun.cs_5_0.hlsl's
Texture2D<float4> late_reflection : register(t61);  // rgb the light the rays bring, w not 0: traced in this frame
TextureCube<float3> environment : register(t62);    // the game's
Texture2D<float4> late_torches : register(t63);     // rgb the torches' light, w above 0: worked out in this frame
SamplerState trilinear : register(s12);

cbuffer game_lighting : register(b10)  // its first number
{
  uint apply_environment_specular;
}
cbuffer face_rows : register(b11)  // dxbc.hpp FACE_ROWS_SLOT's
{
  float4 pixel_ways[3];
}

// The game's own ambient light at `normal`: its cube, higher than wide (the game's own 1, 4, 1), and its scale.
float3 GameAmbient(float3 normal)
{
  const float3 direction = normalize(normal * float3(1.f, 4.f, 1.f));
  const float3 share = direction * direction;
  const uint3 side = uint3(3u, 5u, 7u) + ((direction < 0.f) ? 1u : 0u);
  return (sun.Load(int3(side.x, 0, 0)).rgb * share.x + sun.Load(int3(side.y, 0, 0)).rgb * share.y + sun.Load(int3(side.z, 0, 0)).rgb * share.z) * sun.Load(int3(4, 0, 0)).w;
}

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
    if ((late_flags & (LATE_SOLID | LATE_NO_AMBIENT | LATE_REFLECTION)) == LATE_SOLID) discard;
    visibility = ((late_flags & LATE_SOLID) != 0u) ? 1.f : (1.f - bed_occlusion.Load(pixel)) * (1.f - bed_tint.Load(pixel).rgb);
  }
  float3 added = 0.f;
  if ((late_flags & (LATE_BOUNCE | LATE_REFLECTION | LATE_TORCHES)) != 0u) {
    // No answer: the game's own light back where the pair goes without it.
    const ForwardSurface own = UnpackForwardSurface(drawn_material.Load(pixel), drawn_depth.Load(pixel));
    if ((late_flags & LATE_BOUNCE) != 0u) {
      const float4 bounce = late_bounce.Load(pixel);
      if (bounce.w > 0.f) {
        added = bounce.rgb * bounce_strength;
      } else if ((late_flags & LATE_NO_AMBIENT) != 0u) {
        added = GameAmbient(own.normal);
      }
      added *= own.albedo * (1.f - own.reflectance);
    }
    if ((late_flags & LATE_REFLECTION) != 0u) {
      const float4 reflection = late_reflection.Load(pixel);
      if (reflection.w != 0.f) {
        added += reflection.rgb;
      } else if (apply_environment_specular != 0u) {
        const float3 on_pixel = float3(position.xy, 1.f);
        const float3 way = normalize(float3(dot(pixel_ways[0].xyz, on_pixel), dot(pixel_ways[1].xyz, on_pixel), dot(pixel_ways[2].xyz, on_pixel)));
        added += environment.SampleLevel(trilinear, reflect(way, own.normal), own.roughness * 8.f) * ForwardGameShine(own, way);
      }
    }
    if ((late_flags & LATE_TORCHES) != 0u) {
      const float4 torches = late_torches.Load(pixel);
      if (torches.w > 0.f) {
        added += torches.rgb;
      }
    }
    added *= own.fog_share;
  }
  const float3 light = lit.Load(pixel);
  const float3 mixed = ((1.f - visibility) * shadow) + (visibility * light) + added;
  if ((late_flags & LATE_HALF_STEPS) == 0u) return float4(mixed, 0.f);  // 10 bits of mantissa, as NVIDIA's; the alpha is not written
  // 6, 6 and 5 bits of mantissa; under 2^-14, both formats' smallest normal, the codes lie as far apart as at it.
  const float3 shadow_exponent = asfloat(asuint(max(shadow, 6.103515625e-5f)) & 0x7F800000u);
  const float3 light_exponent = asfloat(asuint(max(light, 6.103515625e-5f)) & 0x7F800000u);
  const float3 half_code = (((1.f - visibility) * shadow_exponent) + (visibility * light_exponent)) * float3(1.f / 128.f, 1.f / 128.f, 1.f / 64.f);
  return float4(mixed + half_code, 0.f);
}
